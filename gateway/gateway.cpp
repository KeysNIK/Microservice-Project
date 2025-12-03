#include <cpprest/http_listener.h>
#include <cpprest/http_client.h>
#include "json.hpp"
#include <iostream>
#include <thread>
#include <chrono>
#include <memory>
#include <atomic>

using namespace std;
using namespace web;
using namespace web::http;
using namespace web::http::client;
using namespace web::http::experimental::listener;
using namespace utility;

using Json = nlohmann::json;

class GetAWay {
private:
    http_listener listener;
    http_client database_client;
    atomic<bool> is_healthy{ true };
    atomic<bool> health_check_running{ true };
    thread health_check_thread;
    atomic<int> consecutive_failures{ 0 };
    const int MAX_CONSECUTIVE_FAILURES = 3;

    bool test_db_connection() {
        try {
            http_client test_client(U("http://db-service:8080"));
            try {
                auto response = test_client.request(methods::GET, U("/health")).get();
                if (response.status_code() == 200) {
                    consecutive_failures = 0;
                    cout << "✓ DB health check successful" << endl;
                    return true;
                }
            }
            catch (...) {

            }

            Json test_data = { {"login", "health_check"}, {"password", "health_check"} };
            string_t json_body = conversions::to_string_t(test_data.dump());

            auto response = test_client.request(
                methods::POST,
                U("/login"),
                json_body,
                U("application/json")
            ).get();

            bool healthy = response.status_code() != 500 && response.status_code() != 503;

            if (healthy) {
                consecutive_failures = 0;
                cout << "✓ DB connection test successful (status: " << response.status_code() << ")" << endl;
            }
            else {
                consecutive_failures++;
                cout << "✗ DB connection test failed (status: " << response.status_code() << ")" << endl;
            }

            return healthy;
        }
        catch (const exception& e) {
            consecutive_failures++;
            cout << "✗ DB connection test exception: " << e.what() << endl;
            return false;
        }
    }

    void health_check_loop() {
        int check_count = 0;

        while (health_check_running) {
            this_thread::sleep_for(chrono::seconds(15));

            bool db_healthy = test_db_connection();
            check_count++;

            if (!db_healthy) {
                if (consecutive_failures >= MAX_CONSECUTIVE_FAILURES && is_healthy) {
                    cout << "⚠️ DB service unavailable after " << consecutive_failures
                        << " consecutive failures" << endl;
                    is_healthy = false;
                }
            }
            else if (db_healthy && !is_healthy) {
                cout << "✅ DB service is back online! Recovery successful." << endl;
                is_healthy = true;
                consecutive_failures = 0;
            }

            if (check_count % 10 == 0) {
                cout << "Health check summary: " << check_count << " checks, "
                    << "DB healthy: " << (db_healthy ? "yes" : "no")
                    << ", Gateway status: " << (is_healthy ? "healthy" : "unhealthy") << endl;
            }
        }
    }

public:
    GetAWay(const string_t& url)
        : database_client(U("http://db-service:8080"))
        , listener(url)
    {
        cout << "Testing initial DB connection..." << endl;
        if (test_db_connection()) {
            cout << "✅ Initial DB connection successful" << endl;
        }
        else {
            cout << "⚠️ Initial DB connection failed, will retry..." << endl;
        }

        setup_handlers();

        health_check_thread = thread([this]() {
            this->health_check_loop();
            });

        cout << "Gateway initialized for URL: " << utility::conversions::to_utf8string(url) << endl;
        cout << "DB Service URL: http://db-service:8080" << endl;
    }

    ~GetAWay() {
        health_check_running = false;
        if (health_check_thread.joinable()) {
            health_check_thread.join();
        }
    }

private:
    void setup_handlers() {
        listener.support(methods::POST, [this](http_request request) {
            this->handle_post(request);
            });

        listener.support(methods::GET, [this](http_request request) {
            auto path = request.relative_uri().path();
            if (path == U("/health") || path == U("/")) {
                handle_health_check(request);
            }
            else {
                request.reply(status_codes::NotFound);
            }
            });

        listener.support(methods::OPTIONS, [](http_request request) {
            http_response response(status_codes::OK);
            add_cors_headers(response);
            request.reply(response);
            });
    }

    void handle_post(http_request request) {
        auto path = request.relative_uri().path();
        cout << "Received POST request to: " << utility::conversions::to_utf8string(path) << endl;

        add_cors_headers(request);

        request.extract_string().then([this, request, path](string_t body) {
            try {
                if (!validate_json_body(body)) {
                    send_error(request, 400, "Invalid JSON body");
                    return;
                }

                if (path == U("/register")) {
                    handle_db_request(request, U("/register"), body);
                }
                else if (path == U("/login")) {
                    handle_db_request(request, U("/login"), body);
                }
                else if (path == U("/profile")) {
                    handle_db_request(request, U("/profile"), body);
                }
                else {
                    send_error(request, 404, "Endpoint not found");
                }
            }
            catch (const exception& e) {
                send_error(request, 500, "Internal server error: " + string(e.what()));
            }
            });
    }

    void handle_db_request(http_request request, const string_t& endpoint, const string_t& body) {
        if (!is_healthy) {
            send_error(request, 503, "Service temporarily unavailable. DB service is down. Retrying...");

            if (test_db_connection() && consecutive_failures == 0) {
                cout << "✅ Connection restored via request!" << endl;
                is_healthy = true;

                try {
                    http_response response = database_client.request(
                        methods::POST, endpoint, body, U("application/json")
                    ).get();
                    send_json_response(request, response.status_code(), response.extract_string().get());
                }
                catch (const exception& e) {
                    send_error(request, 502, "Request failed after recovery: " + string(e.what()));
                }
            }
            return;
        }

        try {
            auto start_time = chrono::high_resolution_clock::now();

            http_response response = database_client.request(
                methods::POST, endpoint, body, U("application/json")
            ).get();

            auto end_time = chrono::high_resolution_clock::now();
            auto duration = chrono::duration_cast<chrono::milliseconds>(end_time - start_time);

            cout << "DB request to " << utility::conversions::to_utf8string(endpoint)
                << " completed in " << duration.count() << "ms" << endl;

            send_json_response(request, response.status_code(), response.extract_string().get());

        }
        catch (const exception& e) {
            cerr << "Request to " << utility::conversions::to_utf8string(endpoint)
                << " failed: " << e.what() << endl;

            if (!test_db_connection()) {
                is_healthy = false;
            }

            send_error(request, 502, "Bad gateway: " + string(e.what()));
        }
    }

    void handle_health_check(http_request request) {
        bool current_db_status = test_db_connection();

        Json health_status = {
            {"service", "gateway"},
            {"status", is_healthy ? "healthy" : "unhealthy"},
            {"timestamp", chrono::duration_cast<chrono::seconds>(
                chrono::system_clock::now().time_since_epoch()).count()},
            {"db_service_available", current_db_status},
            {"consecutive_failures", consecutive_failures.load()},
            {"details", is_healthy ?
                "All systems operational" :
                "DB service is unavailable, automatic recovery in progress"}
        };

        http_response response(status_codes::OK);
        add_cors_headers(response);
        response.set_body(health_status.dump(), "application/json");
        request.reply(response);
    }

    static bool validate_json_body(const string_t& body) {
        try {
            auto parsed = Json::parse(body);
            return true;
        }
        catch (const Json::exception&) {
            return false;
        }
    }

    static void add_cors_headers(http_request& request) {
        http_response response(status_codes::OK);
        add_cors_headers(response);
        if (request.method() == methods::OPTIONS) {
            request.reply(response);
        }
    }

    static void add_cors_headers(http_response& response) {
        response.headers().add(U("Access-Control-Allow-Origin"), U("*"));
        response.headers().add(U("Access-Control-Allow-Methods"), U("GET, POST, OPTIONS"));
        response.headers().add(U("Access-Control-Allow-Headers"), U("Content-Type, Authorization"));
        response.headers().add(U("Access-Control-Max-Age"), U("86400"));
    }

    void send_json_response(http_request request, int status, const string_t& data) {
        http_response response(status_codes::OK);
        response.set_status_code(status);
        add_cors_headers(response);
        response.set_body(data, U("application/json"));
        request.reply(response);
    }

    void send_error(http_request request, int status, const string& message) {
        Json error = {
            {"success", false},
            {"error", message},
            {"timestamp", chrono::duration_cast<chrono::seconds>(
                chrono::system_clock::now().time_since_epoch()).count()}
        };

        http_response response(status_codes::OK);
        response.set_status_code(status);
        add_cors_headers(response);
        response.set_body(conversions::to_string_t(error.dump()), U("application/json"));
        request.reply(response);
    }

public:
    pplx::task<void> open() { return listener.open(); }
    pplx::task<void> close() {
        health_check_running = false;
        if (health_check_thread.joinable()) {
            health_check_thread.join();
        }
        return listener.close();
    }

    bool health_status() const { return is_healthy; }
};

int main() {
    GetAWay gateway(U("http://0.0.0.0:8085"));

    try {
        gateway.open().wait();
        cout << "Gateway is running on http://0.0.0.0:8085" << endl;
        cout << "Health endpoint: http://localhost:8085/health" << endl;
        cout << "Gateway will automatically recover when DB service is available" << endl;

        while (true) {
            this_thread::sleep_for(chrono::seconds(60));
            if (!gateway.health_status()) {
                cout << "⚠️ Gateway status: DB service unavailable (recovery in progress)" << endl;
            }
            else {
                cout << "✅ Gateway status: All systems operational" << endl;
            }
        }

        gateway.close().wait();
    }
    catch (const exception& e) {
        cerr << "Gateway Error: " << e.what() << endl;
        return 1;
    }

    return 0;
}