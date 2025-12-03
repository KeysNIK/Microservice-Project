#include <iostream>
#include <locale>
#include <vector>
#include <cstdlib> 
#include "json.hpp"
#include <cpprest/http_client.h>

using namespace std;
using namespace web;
using namespace web::http;
using namespace web::http::client;
using namespace utility;

using Json = nlohmann::json;

http_client Client(U("http://gateway:8085"));

Json send_data(string method, Json data) {
    try {
        string_t json_body = conversions::to_string_t(data.dump());
        string_t endpoint;
        web::http::method http_method;

        if (method == "register") {
            endpoint = U("/register");
            http_method = methods::POST;
        }
        else if (method == "login") {
            endpoint = U("/login");
            http_method = methods::POST;
        }
        else if (method == "profile") {
            endpoint = U("/profile");
            http_method = methods::POST;
        }
        else {
            return { {"success", false}, {"error", "Unknown method"} };
        }

        http_response response = Client.request(http_method, endpoint, json_body, U("application/json")).get();
        string_t response_str = response.extract_string().get();
        string std_response = conversions::to_utf8string(response_str);
        Json result = Json::parse(std_response);

        return result;
    }
    catch (const exception& e) {
        return { {"success", false}, {"error", e.what()} };
    }
}

int user_id = 0;

static void Main() {
    system("clear"); 
    cout << "=== ПРОЕКТ РЕГИСТРАЦИИ ПОЛЬЗОВАТЕЛЕЙ ИСПОЛЬЗУЯ МИКРОСЕРВИСЫ ===" << endl
        << endl
        << "Для выбора действия введи нужное число" << endl
        << endl
        << "1. Войти в аккаунт" << endl
        << "2. Регистрация нового аккаунта" << endl
        << "3. Информация об аккаунте" << endl
        << endl
        << "Ваш выбор: ";
}

static void MainAuth() {
    system("clear");
    cout << "=== ПРОЕКТ РЕГИСТРАЦИИ ПОЛЬЗОВАТЕЛЕЙ ИСПОЛЬЗУЯ МИКРОСЕРВИСЫ ===" << endl
        << endl
        << "Для выбора действия введи нужное число" << endl
        << endl
        << "1. Информация об аккаунте" << endl
        << "2. Выйти из аккаунта" << endl
        << endl
        << "Ваш выбор: ";
}

static void Exit() {
    user_id = 0;
}

static void Login() {
    Json data;
    string login, password;

    system("clear");
    cout << "=== ПРОЕКТ РЕГИСТРАЦИИ ПОЛЬЗОВАТЕЛЕЙ ИСПОЛЬЗУЯ МИКРОСЕРВИСЫ ===" << endl
        << endl
        << "Для входа введите логин: ";
    cin >> login;
    cout << endl << "Для входа введите пароль: ";
    cin >> password;

    data["login"] = login;
    data["password"] = password;
    Json result = send_data("login", data);

    if (result["success"] == true) {
        cout << result.value("message", "Unknown message") << endl;
        user_id = result["id"];
    } else {
        cout << result.value("error", "Unknown error") << endl;
    }

    cout << "Нажмите Enter для продолжения...";
    cin.ignore();
    cin.get();
}

static void Register() {
    Json data;
    string login, password, name, phone_number;

    system("clear");
    cout << "=== ПРОЕКТ РЕГИСТРАЦИИ ПОЛЬЗОВАТЕЛЕЙ ИСПОЛЬЗУЯ МИКРОСЕРВИСЫ ===" << endl
        << endl
        << "Для регистрации введите логин: ";
    cin >> login;
    cout << endl << "Для регистрации введите пароль: ";
    cin >> password;
    cout << endl << "Для регистрации введите имя: ";
    cin >> name;
    cout << endl << "Для регистрации введите номер телефона: ";
    cin >> phone_number;

    data["login"] = login;
    data["password"] = password;
    data["name"] = name;
    data["phone_number"] = phone_number;

    Json result = send_data("register", data);
    system("clear");

    if (result["success"] == true) {
        cout << result.value("message", "Unknown message") << endl;
        user_id = result["id"];
    } else {
        cout << result.value("error", "Unknown error") << endl;
    }

    cout << "Нажмите Enter для продолжения...";
    cin.ignore();
    cin.get();
}

static void Profile() {
    system("clear");
    Json data;
    data["id"] = user_id;
    Json result = send_data("profile", data);

    if (result["success"] == true) {
        string login = result["data"].value("login", "Не указан");
        string name = result["data"].value("name", "Не указано");
        string phone_number = result["data"].value("phone_number", "Не указан");
        string created_t = result["data"].value("created_at", "Не указана");

        cout << "=== ПРОЕКТ РЕГИСТРАЦИИ ПОЛЬЗОВАТЕЛЕЙ ИСПОЛЬЗУЯ МИКРОСЕРВИСЫ ===" << endl
            << endl
            << "ПРОФИЛЬ" << endl
            << "ЛОГИН: " << login << endl
            << "ИМЯ: " << name << endl
            << "НОМЕР ТЕЛЕФОНА: " << phone_number << endl
            << "ДАТА СОЗДАНИЯ: " << created_t << endl
            << endl;
    } else {
        cout << "Error: " << result.value("error", "Unknown error") << endl;
    }

    cout << "Нажмите Enter для продолжения...";
    cin.ignore();
    cin.get();
}

int main() {
    setlocale(0, "");

    while (true) {
        if (user_id == 0) {
            int answer;
            Main();
            cin >> answer;
            system("clear");

            switch (answer) {
            case 1: Login(); break;
            case 2: Register(); break;
            case 3: Profile(); break;
            default: cout << "Нет такого пункта меню" << endl; break;
            }
        } else {
            int answer;
            MainAuth();
            cin >> answer;
            system("clear");

            switch (answer) {
            case 1: Profile(); break;
            case 2: Exit(); break;
            default: cout << "Нет такого пункта меню" << endl; break;
            }
        }
    }
    return 0;
}