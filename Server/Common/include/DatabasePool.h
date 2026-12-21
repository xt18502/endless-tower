#pragma once

#include <mysql/mysql.h>
#include <memory>
#include <string>
#include <vector>
#include <functional>

class DBConnection
{
public:
    DBConnection();
    ~DBConnection();

    bool Connect(const std::string& host, uint16_t port, const std::string& user,
                 const std::string& password, const std::string& database);
    void Close();
    bool Execute(const std::string& sql);
    bool Query(const std::string& sql);
    MYSQL_RES* GetResult();
    bool NextRow();
    void FreeResult();
    uint32_t GetInsertId();
    uint32_t GetAffectedRows();
    uint32_t GetErrorNo() const;

    std::string EscapeString(const std::string& str);

private:
    MYSQL* conn_;
};

class DatabasePool
{
public:
    static DatabasePool& Instance();

    bool Initialize(const std::string& host, uint16_t port, const std::string& user,
                    const std::string& password, const std::string& database, uint32_t pool_size);
    void Shutdown();

    std::unique_ptr<DBConnection> GetConnection();
    void ReturnConnection(std::unique_ptr<DBConnection> conn);
    bool IsInitialized() const { return !connections_.empty(); }

private:
    DatabasePool() = default;
    ~DatabasePool() = default;
    DatabasePool(const DatabasePool&) = delete;
    DatabasePool& operator=(const DatabasePool&) = delete;

    std::vector<std::unique_ptr<DBConnection>> connections_;
    std::string host_;
    uint16_t port_;
    std::string user_;
    std::string password_;
    std::string database_;
    uint32_t pool_size_;
};