FROM ubuntu:22.04

# Устанавливаем системные зависимости
RUN apt-get update && apt-get install -y \
    g++ \
    cmake \
    make \
    libcpprest-dev \
    libssl-dev \
    nlohmann-json3-dev \
    locales \
    net-tools \
    iproute2 \
    curl \
    && rm -rf /var/lib/apt/lists/*

# Устанавливаем локали для поддержки UTF-8
RUN locale-gen en_US.UTF-8
ENV LANG=en_US.UTF-8
ENV LANGUAGE=en_US:en
ENV LC_ALL=en_US.UTF-8

WORKDIR /app

COPY . .

# Компилируем с оптимизациями для производительности
RUN g++ -std=c++17 -O3 -o performance_test performance_test.cpp \
    -lcpprest \
    -lssl \
    -lcrypto \
    -lpthread \
    -DNDEBUG

# Простой запуск без sysctl
CMD ["./performance_test"]