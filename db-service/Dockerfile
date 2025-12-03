FROM ubuntu:20.04

ENV DEBIAN_FRONTEND=noninteractive

RUN apt-get update && apt-get install -y \
    g++ \
    cmake \
    make \
    wget \
    curl \
    gnupg \
    software-properties-common \
    && rm -rf /var/lib/apt/lists/*

# Добавление репозитория для cpprestsdk
RUN wget -O - https://packages.microsoft.com/keys/microsoft.asc | apt-key add -
RUN apt-add-repository https://packages.microsoft.com/ubuntu/20.04/prod

# Установка cpprestsdk, pqxx и зависимостей
RUN apt-get update && apt-get install -y \
    libcpprest-dev \
    libssl-dev \
    libpqxx-dev \
    libboost-system-dev \
    libboost-date-time-dev \
    libboost-random-dev \
    libboost-filesystem-dev \
    libboost-thread-dev \
    postgresql-server-dev-all \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /app

# Копирование файлов
COPY db_service.cpp ./
COPY json.hpp ./

# Компиляция
RUN g++ -std=c++17 -o db_service db_service.cpp \
    -lcpprest \
    -lpqxx \
    -lssl \
    -lcrypto \
    -lpthread \
    -lboost_system \
    -lboost_chrono

CMD ["./db_service"]