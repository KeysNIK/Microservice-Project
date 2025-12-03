#include <pqxx/pqxx>
#include <cpprest/http_listener.h>
#include <cpprest/json.h>
#include <iostream>
#include <vector>
#include <memory>
#include <mutex>
#include <queue>
#include <thread>
#include <atomic>
#include "json.hpp"

using namespace pqxx;
using namespace std;
using namespace web;
using namespace web::http;
using namespace web::http::experimental::listener;
using namespace utility;

using Json = nlohmann::json;

class ConnectionPool {
private:
    string connection_string;
    queue<unique_ptr<connection>> connections;
    mutex pool_mutex;
    const int MAX_POOL_SIZE = 20;
    atomic<int> active_connections{ 0 };

public:
    ConnectionPool(const string& conn_str) : connection_string(conn_str) {
        initialize_pool();
    }

    void initialize_pool() {
        for (int i = 0; i < 5; ++i) {
            add_connection();
        }
    }

    unique_ptr<connection> get_connection() {
        lock_guard<mutex> lock(pool_mutex);

        if (!connections.empty()) {
            auto conn = move(connections.front());
            connections.pop();
            active_connections++;
            return conn;
        }

        if (active_connections < MAX_POOL_SIZE) {
            active_connections++;
            return create_new_connection();
        }

        return nullptr;
    }

    void return_connection(unique_ptr<connection> conn) {
        if (conn && conn->is_open()) {
            lock_guard<mutex> lock(pool_mutex);
            connections.push(move(conn));
            active_connections--;
        }
    }

private:
    unique_ptr<connection> create_new_connection() {
        try {
            auto conn = make_unique<connection>(connection_string);
            if (conn->is_open()) {
                return conn;
            }
        }
        catch (const exception& e) {
            cerr << "Failed to create connection: " << e.what() << endl;
        }
        return nullptr;
    }

    void add_connection() {
        auto conn = create_new_connection();
        if (conn) {
            connections.push(move(conn));
        }
    }
};

class DataBase {
private:
    ConnectionPool& pool;

public:
    DataBase(ConnectionPool& conn_pool) : pool(conn_pool) {}

    Json GetUser(int id) {
        Json result_json;
        auto conn = pool.get_connection();

        if (!conn) {
            result_json["success"] = false;
            result_json["error"] = "No database connections available";
            return result_json;
        }

        try {
            work txn(*conn);

            string query = "SELECT id_user, name, login, phone_number FROM users WHERE id_user = $1";
            result res = txn.exec_params(query, id);

            if (!res.empty()) {
                auto row = res[0];
                result_json["success"] = true;
                result_json["data"] = Json::object();

                result_json["data"]["id_user"] = row["id_user"].as<int>();
                result_json["data"]["name"] = row["name"].as<string>();
                result_json["data"]["login"] = row["login"].as<string>();
                result_json["data"]["phone_number"] = row["phone_number"].as<string>();
            }
            else {
                result_json["success"] = false;
                result_json["error"] = "User not found";
            }

            txn.commit();
        }
        catch (const exception& e) {
            cerr << "GetUser Error: " << e.what() << endl;
            result_json["success"] = false;
            result_json["error"] = "Database error: " + string(e.what());
        }

        pool.return_connection(move(conn));
        return result_json;
    }

    Json SetUser(const string& name, const string& login, const string& password, const string& phone_number) {
        Json result_json;
        auto conn = pool.get_connection();

        if (!conn) {
            result_json["success"] = false;
            result_json["error"] = "No database connections available";
            return result_json;
        }

        try {
            work txn(*conn);

            result check_login = txn.exec_params(
                "SELECT id_user FROM users WHERE login = $1", login
            );

            if (!check_login.empty()) {
                result_json["success"] = false;
                result_json["error"] = "User with this login already exists";
                pool.return_connection(move(conn));
                return result_json;
            }

            result check_phone = txn.exec_params(
                "SELECT id_user FROM users WHERE phone_number = $1", phone_number
            );

            if (!check_phone.empty()) {
                result_json["success"] = false;
                result_json["error"] = "User with this phone number already exists";
                pool.return_connection(move(conn));
                return result_json;
            }

            result insert_res = txn.exec_params(
                "INSERT INTO users (name, login, password, phone_number) VALUES ($1, $2, $3, $4) RETURNING id_user",
                name, login, password, phone_number
            );

            txn.commit();

            if (!insert_res.empty()) {
                result_json["success"] = true;
                result_json["message"] = "User registered successfully";
                result_json["id"] = insert_res[0][0].as<int>();
            }
        }
        catch (const exception& e) {
            cerr << "SetUser Error: " << e.what() << endl;
            result_json["success"] = false;
            result_json["error"] = "Registration failed: " + string(e.what());
        }

        pool.return_connection(move(conn));
        return result_json;
    }

    Json CheckUser(const string& login, const string& password) {
        Json result_json;
        auto conn = pool.get_connection();

        if (!conn) {
            result_json["success"] = false;
            result_json["error"] = "No database connections available";
            return result_json;
        }

        try {
            work txn(*conn);

            result check_user = txn.exec_params(
                "SELECT id_user FROM users WHERE login = $1 AND password = $2",
                login, password
            );

            if (!check_user.empty()) {
                result_json["success"] = true;
                result_json["message"] = "Login successful";
                result_json["id"] = check_user[0][0].as<int>();
            }
            else {
                result_json["success"] = false;
                result_json["error"] = "Invalid login or password";
            }
        }
        catch (const exception& e) {
            cerr << "CheckUser Error: " << e.what() << endl;
            result_json["success"] = false;
            result_json["error"] = "Login failed: " + string(e.what());
        }

        pool.return_connection(move(conn));
        return result_json;
    }
};

class DBService {
private:
    http_listener listener;
    unique_ptr<ConnectionPool> connection_pool;
    unique_ptr<DataBase> db;

    void process_request_async(http_request request, const string& path, const Json& data) {
        thread([this, request, path, data]() {
            try {
                Json result;

                if (path == "/register") {
                    string name = data.value("name", "");
                    string login = data.value("login", "");
                    string password = data.value("password", "");
                    string phone_number = data.value("phone_number", "");

                    result = db->SetUser(name, login, password, phone_number);
                }
                else if (path == "/login") {
                    string login = data.value("login", "");
                    string password = data.value("password", "");

                    result = db->CheckUser(login, password);
                }
                else if (path == "/profile") {
                    int user_id = data.value("id", 0);

                    result = db->GetUser(user_id);
                }
                else {
                    result = { {"success", false}, {"error", "Endpoint not found"} };
                    send_json_response(request, 404, conversions::to_string_t(result.dump()));
                    return;
                }

                send_json_response(request, 200, conversions::to_string_t(result.dump()));
            }
            catch (const exception& e) {
                Json error = { {"success", false}, {"error", "Internal server error"} };
                send_json_response(request, 500, conversions::to_string_t(error.dump()));
            }
            }).detach();
    }

public:
    DBService(const string_t& url) : listener(url) {
        const char* db_host = getenv("DB_HOST");
        const char* db_port = getenv("DB_PORT");

        string connection_string =
            "host=" + string(db_host ? db_host : "host.docker.internal") + " " +
            "port=" + string(db_port ? db_port : "5432") + " " +
            "dbname=mydatabase " +
            "user=myuser " +
            "password=mysecretpassword";

        cout << "Connection string: " << connection_string << endl;

        connection_pool = make_unique<ConnectionPool>(connection_string);

        db = make_unique<DataBase>(*connection_pool);

        listener.support(methods::POST, [this](http_request request) {
            this->handle_post(request);
            });

        cout << "DB Service initialized for URL: " << utility::conversions::to_utf8string(url) << endl;
    }

    void handle_post(http_request request) {
        auto path = request.relative_uri().path();
        cout << "Received POST request to: " << utility::conversions::to_utf8string(path) << endl;

        request.extract_string().then([this, request, path](string_t body) {
            try {
                string std_body = conversions::to_utf8string(body);
                Json request_data = Json::parse(std_body);

                process_request_async(request, conversions::to_utf8string(path), request_data);
            }
            catch (const exception& e) {
                Json error = { {"success", false}, {"error", "Invalid JSON"} };
                send_json_response(request, 400, conversions::to_string_t(error.dump()));
            }
            });
    }

private:
    void send_json_response(http_request request, int status, const string_t& data) {
        http_response response(status_codes::OK);
        response.set_status_code(status);
        response.headers().add("Access-Control-Allow-Origin", "*");
        response.set_body(data, "application/json");
        request.reply(response);
    }

public:
    pplx::task<void> open() { return listener.open(); }
    pplx::task<void> close() { return listener.close(); }
};

int main() {
    DBService db_service(U("http://0.0.0.0:8080"));

    try {
        db_service.open().wait();
        cout << "DB Service is running on http://0.0.0.0:8080" << endl;
        cout << "Service is running in container mode..." << endl;

        while (true) {
            this_thread::sleep_for(chrono::seconds(60));
            cout << "DB Service is still running..." << endl;
        }

        db_service.close().wait();
    }
    catch (const exception& e) {
        cerr << "DB Service Error: " << e.what() << endl;
        return 1;
    }

    return 0;
}