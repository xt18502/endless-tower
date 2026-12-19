#pragma once

#ifdef _WIN32
#include <mysql.h>
#else
// Debian/Ubuntu 的 libmariadb-dev 提供了 mysql/mysql.h 与 mariadb/mysql.h 两种布局
#if defined(__has_include)
#if __has_include(<mysql/mysql.h>)
#include <mysql/mysql.h>
#elif __has_include(<mariadb/mysql.h>)
#include <mariadb/mysql.h>
#else
#include <mysql.h>
#endif
#else
#include <mysql/mysql.h>
#endif
#endif

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

class DBConnection
{
public:
    DBConnection();
    ~DBConnection();

    DBConnection(const DBConnection&) = delete;
    DBConnection& operator=(const DBConnection&) = delete;

    bool Connect(const std::string& host, uint16_t port, const std::string& user,
                 const std::string& password, const std::string& database);
    void Close();
    bool Ping();

    bool Execute(const std::string& sql);
    bool Query(const std::string& sql);
    MYSQL_RES* GetResult();
    bool NextRow();
    MYSQL_ROW GetRow() const { return row_; }
    void FreeResult();
    uint32_t GetInsertId();
    uint32_t GetAffectedRows();

    // 转义字符串，返回可直接拼接进 SQL 的安全字面量内容
    std::string EscapeString(const std::string& str);

    const std::string& GetLastError() const { return last_error_; }

private:
    MYSQL* conn_;
    MYSQL_RES* result_;
    MYSQL_ROW row_;
    std::string last_error_;
};

class DatabasePool;

// 连接归还由 deleter 自动完成，调用方无需显式 ReturnConnection 也不会泄漏连接池槽位
struct DBConnectionDeleter
{
    void operator()(DBConnection* conn) const;
};

using DBConnectionPtr = std::unique_ptr<DBConnection, DBConnectionDeleter>;

class DatabasePool
{
public:
    static DatabasePool& Instance();

    bool Initialize(const std::string& host, uint16_t port, const std::string& user,
                    const std::string& password, const std::string& database, uint32_t pool_size);
    void Shutdown();

    // 取连接：池空且已达上限时最多等待 timeout，超时返回 nullptr
    DBConnectionPtr GetConnection(std::chrono::milliseconds timeout = std::chrono::seconds(5));
    void ReturnConnection(DBConnectionPtr conn);
    void ReturnConnectionRaw(DBConnection* conn);

    bool IsInitialized() const;
    size_t AvailableCount() const;
    uint32_t PoolSize() const;

private:
    DatabasePool() = default;
    ~DatabasePool() = default;
    DatabasePool(const DatabasePool&) = delete;
    DatabasePool& operator=(const DatabasePool&) = delete;

    std::unique_ptr<DBConnection> CreateConnection();

    mutable std::mutex mutex_;
    std::condition_variable condition_;
    std::vector<std::unique_ptr<DBConnection>> connections_;
    std::string host_;
    uint16_t port_ = 0;
    std::string user_;
    std::string password_;
    std::string database_;
    uint32_t pool_size_ = 0;
    uint32_t total_created_ = 0;
    bool initialized_ = false;
    bool shutdown_ = false;
};
