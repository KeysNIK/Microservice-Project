#include <cpprest/http_client.h>
#include <cpprest/json.h>
#include <iostream>
#include <vector>
#include <thread>
#include <chrono>
#include <atomic>
#include <iomanip>
#include <random>
#include <mutex>
#include <condition_variable>
#include "json.hpp"
#include <locale>

using namespace std;
using namespace web;
using namespace web::http;
using namespace web::http::client;
using namespace utility;

using Json = nlohmann::json;

class PerformanceTester {
private:
    string base_url;
    http_client client;
    atomic<int> successful_requests;
    atomic<int> failed_requests;
    vector<string> endpoints;
    vector<Json> test_data;

    atomic<int> active_requests{ 0 };
    const int MAX_CONCURRENT_REQUESTS = 50;
    mutex request_mutex;
    condition_variable request_cv;

    bool wait_for_gateway() {
        const int max_attempts = 10;
        const int delay_seconds = 2;

        for (int attempt = 1; attempt <= max_attempts; ++attempt) {
            try {
                cout << "Attempt " << attempt << " to connect to gateway..." << endl;

                auto response = client.request(methods::GET, U("/health")).get();

                if (response.status_code() == 200) {
                    string response_body = response.extract_string().get();
                    cout << "✓ Gateway is ready and responding!" << endl;
                    cout << "Health response: " << response_body << endl;
                    return true;
                }
                else {
                    cout << "✗ Gateway returned status: " << response.status_code() << endl;
                }

            }
            catch (const exception& e) {
                cout << "✗ Gateway not ready: " << e.what() << endl;
                if (attempt < max_attempts) {
                    cout << "Retrying in " << delay_seconds << " seconds..." << endl;
                    this_thread::sleep_for(chrono::seconds(delay_seconds));
                }
            }
        }

        cerr << "Failed to connect to gateway after " << max_attempts << " attempts" << endl;
        return false;
    }

    bool test_endpoint_availability(const string& endpoint) {
        try {
            Json data;

            if (endpoint == "/register") {
                data = {
                    {"name", "availability_test_user"},
                    {"login", "availability_test"},
                    {"password", "test123"},
                    {"phone_number", "+10000000000"}
                };
            }
            else if (endpoint == "/login") {
                data = {
                    {"login", "test"},
                    {"password", "test"}
                };
            }
            else if (endpoint == "/profile") {
                data = {
                    {"id", 1}
                };
            }

            string_t json_body = conversions::to_string_t(data.dump());

            cout << "Testing endpoint " << endpoint << " with data: " << data.dump() << endl;

            http_response response = client.request(
                methods::POST,
                conversions::to_string_t(endpoint),
                json_body,
                U("application/json")
            ).get();

            string response_body = response.extract_string().get();
            cout << "Endpoint " << endpoint << " response: " << response.status_code()
                << " - " << response_body << endl;

            if (response.status_code() == 200) {
                cout << "✓ Endpoint " << endpoint << " is fully operational" << endl;
                return true;
            }
            else if (response.status_code() >= 400 && response.status_code() < 600) {
                cout << "✓ Endpoint " << endpoint << " is available (returned error "
                    << response.status_code() << ")" << endl;
                return true;
            }

        }
        catch (const exception& e) {
            cout << "✗ Endpoint " << endpoint << " connection failed: " << e.what() << endl;
        }
        return false;
    }

    string generate_unique_username() {
        random_device rd;
        mt19937 gen(rd());
        uniform_int_distribution<> dis(10000, 99999);
        return "testuser_" + to_string(dis(gen));
    }

    string generate_unique_phone() {
        random_device rd;
        mt19937 gen(rd());
        uniform_int_distribution<> dis(1000000, 9999999);
        return "+123456" + to_string(dis(gen));
    }

public:
    PerformanceTester(const string& url)
        : base_url(url)
        , client(conversions::to_string_t(url))
        , successful_requests(0)
        , failed_requests(0)
    {
        endpoints = {
            "/register",
            "/login",
            "/profile"
        };

        test_data = {
            {{"name", ""}, {"login", ""}, {"password", "testpass123"}, {"phone_number", ""}},
            {{"login", "test"}, {"password", "test"}},
            {{"id", 1}}
        };
    }

    bool initialize() {
        cout << "Initializing performance tester..." << endl;

        if (!wait_for_gateway()) {
            return false;
        }

        cout << "\nTesting endpoint availability:" << endl;
        vector<string> available_endpoints;

        for (const auto& endpoint : endpoints) {
            if (test_endpoint_availability(endpoint)) {
                available_endpoints.push_back(endpoint);
            }
            cout << "---" << endl;
        }

        if (available_endpoints.empty()) {
            cerr << "ERROR: No endpoints are available! Possible issues:" << endl;
            cerr << "1. Gateway is not properly configured" << endl;
            cerr << "2. DB service is not running" << endl;
            cerr << "3. Database connection issues" << endl;
            cerr << "4. Incorrect endpoint paths" << endl;
            return false;
        }

        endpoints = available_endpoints;
        cout << "\n✓ Available endpoints: " << available_endpoints.size() << "/3" << endl;
        for (const auto& ep : available_endpoints) {
            cout << "  - " << ep << endl;
        }

        string unique_user = generate_unique_username();
        string unique_phone = generate_unique_phone();

        test_data[0] = {
            {"name", unique_user},
            {"login", unique_user},
            {"password", "testpass123"},
            {"phone_number", unique_phone}
        };

        cout << "Using test data:" << endl;
        cout << "  Register: " << test_data[0].dump() << endl;
        cout << "  Login: " << test_data[1].dump() << endl;
        cout << "  Profile: " << test_data[2].dump() << endl;

        return true;
    }

    void test_single_request(const string& endpoint, const Json& data) {
        {
            unique_lock<mutex> lock(request_mutex);
            request_cv.wait(lock, [this]() {
                return active_requests < MAX_CONCURRENT_REQUESTS;
                });
            active_requests++;
        }

        string_t json_body = conversions::to_string_t(data.dump());

        try {
            auto start = chrono::high_resolution_clock::now();

            http_response response = client.request(
                methods::POST,
                conversions::to_string_t(endpoint),
                json_body,
                U("application/json")
            ).get();

            auto end = chrono::high_resolution_clock::now();
            auto duration = chrono::duration_cast<chrono::milliseconds>(end - start);

            if (response.status_code() == 200) {
                successful_requests++;
                cout << "✓ " << endpoint << " OK (" << duration.count() << "ms)" << endl;
            }
            else {
                failed_requests++;
                cout << "✗ " << endpoint << " HTTP " << response.status_code() << endl;
            }
        }
        catch (const exception& e) {
            failed_requests++;
            string error_msg = e.what();
            cout << "✗ " << endpoint << " ERROR: " << error_msg << endl;

            if (error_msg.find("status line") != string::npos ||
                error_msg.find("connection") != string::npos) {
                this_thread::sleep_for(chrono::milliseconds(20));
            }
        }

        {
            lock_guard<mutex> lock(request_mutex);
            active_requests--;
            request_cv.notify_one();
        }
    }

    void test_random_endpoint() {
        if (endpoints.empty()) {
            cout << "No available endpoints!" << endl;
            return;
        }

        random_device rd;
        mt19937 gen(rd());
        uniform_int_distribution<> dis(0, endpoints.size() - 1);

        int endpoint_index = dis(gen);
        string endpoint = endpoints[endpoint_index];
        Json data = test_data[endpoint_index];

        if (endpoint == "/register") {
            data["login"] = generate_unique_username();
            data["name"] = data["login"];
            data["phone_number"] = generate_unique_phone();
        }

        test_single_request(endpoint, data);
    }

    void test_specific_endpoint(const string& endpoint) {
        if (find(endpoints.begin(), endpoints.end(), endpoint) == endpoints.end()) {
            cout << "Endpoint " << endpoint << " is not available!" << endl;
            return;
        }

        Json data;
        if (endpoint == "/register") {
            string unique_user = generate_unique_username();
            data = {
                {"name", unique_user},
                {"login", unique_user},
                {"password", "testpass123"},
                {"phone_number", generate_unique_phone()}
            };
        }
        else if (endpoint == "/login") {
            data = test_data[1];
        }
        else if (endpoint == "/profile") {
            data = test_data[2];
        }
        else {
            data = { {"test", "data"} };
        }

        test_single_request(endpoint, data);
    }

    void run_concurrent_test(int num_requests, int num_threads, const string& endpoint_type = "random") {
        if (endpoints.empty()) {
            cout << "No endpoints available for testing!" << endl;
            return;
        }

        vector<thread> threads;
        successful_requests = 0;
        failed_requests = 0;

        cout << "Starting concurrent test with " << num_threads << " threads, "
            << num_requests << " requests per thread" << endl;
        cout << "Endpoint type: " << endpoint_type << endl;
        cout << "Max concurrent requests: " << MAX_CONCURRENT_REQUESTS << endl;

        auto start_time = chrono::high_resolution_clock::now();

        for (int i = 0; i < num_threads; ++i) {
            threads.emplace_back([this, num_requests, endpoint_type]() {
                for (int j = 0; j < num_requests; ++j) {
                    if (endpoint_type == "random") {
                        this->test_random_endpoint();
                    }
                    else {
                        this->test_specific_endpoint(endpoint_type);
                    }
                }
                });
        }

        for (auto& t : threads) {
            t.join();
        }

        auto end_time = chrono::high_resolution_clock::now();
        auto total_duration = chrono::duration_cast<chrono::seconds>(end_time - start_time);

        print_results(total_duration, num_requests * num_threads);
    }

    void run_sustained_test(int duration_seconds, int target_rps, const string& endpoint_type = "random") {
        if (endpoints.empty()) {
            cout << "No endpoints available for testing!" << endl;
            return;
        }

        vector<thread> threads;
        successful_requests = 0;
        failed_requests = 0;
        atomic<bool> stop_test(false);
        atomic<long> total_requests{ 0 };

        auto start_time = chrono::high_resolution_clock::now();

        auto successful_ptr = &successful_requests;
        auto failed_ptr = &failed_requests;
        auto active_ptr = &active_requests;

        thread stopper([&stop_test, duration_seconds]() {
            this_thread::sleep_for(chrono::seconds(duration_seconds));
            stop_test = true;
            });

        int num_threads = min(20, max(2, target_rps / 10));
        int requests_per_thread_per_second = target_rps / num_threads;
        int delay_ms = max(1, 1000 / requests_per_thread_per_second);

        cout << "Starting sustained test: " << target_rps << " RPS for " << duration_seconds << " seconds" << endl;
        cout << "Using " << num_threads << " threads, " << requests_per_thread_per_second
            << " requests/thread/sec, delay: " << delay_ms << "ms" << endl;

        for (int i = 0; i < num_threads; ++i) {
            threads.emplace_back([this, &stop_test, &total_requests, endpoint_type, delay_ms]() {
                auto last_request_time = chrono::steady_clock::now();

                while (!stop_test) {
                    auto now = chrono::steady_clock::now();
                    auto time_since_last_request = chrono::duration_cast<chrono::milliseconds>(
                        now - last_request_time);

                    if (time_since_last_request.count() >= delay_ms) {
                        if (endpoint_type == "random") {
                            this->test_random_endpoint();
                        }
                        else {
                            this->test_specific_endpoint(endpoint_type);
                        }
                        total_requests++;
                        last_request_time = now;
                    }
                    else {
                        this_thread::sleep_for(chrono::milliseconds(1));
                    }
                }
                });
        }

        thread monitor([&stop_test, &total_requests, successful_ptr, failed_ptr, active_ptr, start_time, target_rps]() {
            while (!stop_test) {
                this_thread::sleep_for(chrono::seconds(5));
                auto current_time = chrono::high_resolution_clock::now();
                auto elapsed = chrono::duration_cast<chrono::seconds>(current_time - start_time);

                long elapsed_count = max((long)1, elapsed.count());
                double current_rps = (double)total_requests / elapsed_count;

                cout << "Progress: " << elapsed.count() << "s/"
                    << "Target RPS: " << target_rps << "/Actual RPS: " << fixed << setprecision(1) << current_rps
                    << ", Success: " << successful_ptr->load()
                    << ", Failed: " << failed_ptr->load()
                    << ", Active: " << active_ptr->load() << endl;
            }
            });

        stopper.join();
        for (auto& t : threads) {
            t.join();
        }
        stop_test = true;
        monitor.join();

        auto end_time = chrono::high_resolution_clock::now();
        auto total_duration = chrono::duration_cast<chrono::seconds>(end_time - start_time);

        print_results(total_duration, total_requests);
    }

    void run_endpoint_comparison_test(int requests_per_endpoint) {
        if (endpoints.empty()) {
            cout << "No endpoints available for testing!" << endl;
            return;
        }

        cout << "\n=== ENDPOINT COMPARISON TEST ===" << endl;

        for (size_t i = 0; i < endpoints.size(); ++i) {
            string endpoint = endpoints[i];
            cout << "\nTesting endpoint: " << endpoint << endl;

            successful_requests = 0;
            failed_requests = 0;

            auto start_time = chrono::high_resolution_clock::now();

            vector<thread> threads;
            int num_threads = 4;

            for (int t = 0; t < num_threads; ++t) {
                threads.emplace_back([this, endpoint, requests_per_endpoint]() {
                    for (int j = 0; j < requests_per_endpoint / 4; ++j) {
                        this->test_specific_endpoint(endpoint);
                    }
                    });
            }

            for (auto& t : threads) {
                t.join();
            }

            auto end_time = chrono::high_resolution_clock::now();
            auto total_duration = chrono::duration_cast<chrono::seconds>(end_time - start_time);

            cout << "Results for " << endpoint << ":" << endl;
            cout << "  Successful: " << successful_requests << endl;
            cout << "  Failed: " << failed_requests << endl;

            if (total_duration.count() > 0) {
                double rps = static_cast<double>(successful_requests) / total_duration.count();
                cout << "  RPS: " << fixed << setprecision(2) << rps << endl;
            }
        }
    }

private:
    void print_results(const chrono::seconds& duration, int total_requests) {
        cout << "\n=== TEST RESULTS ===" << endl;
        cout << "Total time: " << duration.count() << " seconds" << endl;
        cout << "Total requests: " << total_requests << endl;
        cout << "Successful requests: " << successful_requests << endl;
        cout << "Failed requests: " << failed_requests << endl;

        if (duration.count() > 0) {
            double rps = static_cast<double>(successful_requests) / duration.count();
            cout << "Requests per second: " << fixed << setprecision(2) << rps << endl;
        }

        if (total_requests > 0) {
            double success_rate = (static_cast<double>(successful_requests) / total_requests) * 100;
            cout << "Success rate: " << fixed << setprecision(2) << success_rate << "%" << endl;
        }
    }
};

int main() {
    setlocale(0, "");

    cout << "=== Performance Tester ===" << endl;
    cout << "Target: http://gateway:8085" << endl;

    PerformanceTester tester("http://gateway:8085");

    if (!tester.initialize()) {
        cerr << "Performance tester initialization failed!" << endl;
        cerr << "Please check:" << endl;
        cerr << "1. Gateway service is running" << endl;
        cerr << "2. DB service is running" << endl;
        cerr << "3. All containers are in the same network" << endl;
        return 1;
    }

    cout << "\nSelect test type:" << endl;
    cout << "1. Single request to specific endpoint" << endl;
    cout << "2. Multi-thread test" << endl;
    cout << "3. Sustained load test" << endl;
    cout << "4. Endpoint comparison test" << endl;
    cout << "Your choice: ";

    int choice;
    cin >> choice;

    switch (choice) {
    case 1: {
        cout << "Select endpoint:" << endl;
        cout << "1. /register" << endl;
        cout << "2. /login" << endl;
        cout << "3. /profile" << endl;
        cout << "Your choice: ";
        int endpoint_choice;
        cin >> endpoint_choice;

        string endpoint;
        switch (endpoint_choice) {
        case 1: endpoint = "/register"; break;
        case 2: endpoint = "/login"; break;
        case 3: endpoint = "/profile"; break;
        default: endpoint = "/login"; break;
        }

        tester.test_specific_endpoint(endpoint);
        break;
    }

    case 2: {
        cout << "Requests per thread: ";
        int requests_per_thread;
        cin >> requests_per_thread;

        cout << "Number of threads: ";
        int num_threads;
        cin >> num_threads;

        cout << "Endpoint type (random/register/login/profile): ";
        string endpoint_type;
        cin >> endpoint_type;

        tester.run_concurrent_test(requests_per_thread, num_threads, endpoint_type);
        break;
    }

    case 3: {
        cout << "Test duration (seconds): ";
        int duration;
        cin >> duration;

        cout << "Requests per second: ";
        int rps;
        cin >> rps;

        cout << "Endpoint type (random/register/login/profile): ";
        string endpoint_type;
        cin >> endpoint_type;

        tester.run_sustained_test(duration, rps, endpoint_type);
        break;
    }

    case 4: {
        cout << "Requests per endpoint: ";
        int requests_per_endpoint;
        cin >> requests_per_endpoint;

        tester.run_endpoint_comparison_test(requests_per_endpoint);
        break;
    }

    default:
        cout << "Invalid choice" << endl;
    }

    return 0;
}