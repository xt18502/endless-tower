#include "DatabasePool.h"
#include "Logger.h"
#include <chrono>

DBConnection::DBConnection() : conn_(nullptr)
{
}

DBConnection::~DBConnection()
{
    Close();
}

bool DBConnection::Connect(const std::string& host, uint16_t port, const std::string& user,
                           const std::string& password, const std::string& database)
{
    conn_ = mysql_init(nullptr);
    if (!conn_)
    {
        LOG_ERROR("Failed to initialize MySQL connection");
        return false;
    }

    if (!mysql_real_connect(conn_, host.c_str(), user.c_str(), password.c_str(),
                           database.c_str(), port, nullptr, 0))
    {
        LOG_ERROR("Failed to connect to MySQL: {}", mysql_error(conn_));
        Close();
        return false;
    }

    mysql_set_character_set(conn_, "utf8mb4");
    LOG_INFO("MySQL connection established");
    return true;
}

void DBConnection::Close()
{
    if (conn_)
    {
        mysql_close(conn_);
        conn_ = nullptr;
    }
}

bool DBConnection::Execute(const std::string& sql)
{
    if (!conn_) return false;
    if (mysql_query(conn_, sql.c_str()) != 0)
    {
        LOG_ERROR("MySQL execute failed: {} | sql={}", mysql_error(conn_), sql.substr(0, 256));
        return false;
    }
    return true;
}

bool DBConnection::Query(const std::string& sql)
{
    if (!conn_) return false;
    if (mysql_query(conn_, sql.c_str()) != 0)
    {
        LOG_ERROR("MySQL query failed: {} | sql={}", mysql_error(conn_), sql.substr(0, 256));
        return false;
    }
    return true;
}

MYSQL_RES* DBConnection::GetResult()
{
    if (!conn_) return nullptr;
    return mysql_store_result(conn_);
}

bool DBConnection::NextRow()
{
    if (!conn_) return false;
    MYSQL_ROW row = mysql_fetch_row(GetResult());
    return row != nullptr;
}

void DBConnection::FreeResult()
{
    if (conn_) mysql_free_result(GetResult());
}

uint32_t DBConnection::GetInsertId()
{
    if (!conn_) return 0;
    return static_cast<uint32_t>(mysql_insert_id(conn_));
}

uint32_t DBConnection::GetAffectedRows()
{
    if (!conn_) return 0;
    return static_cast<uint32_t>(mysql_affected_rows(conn_));
}

uint32_t DBConnection::GetErrorNo() const
{
    if (!conn_) return 0;
    return mysql_errno(conn_);
}

std::string DBConnection::EscapeString(const std::string& str)
{
    if (!conn_) return str;

    // 按最坏情况（每个字符转义为 2 字节）预留缓冲区，避免长文本（如云存档）溢出
    std::string escaped(str.size() * 2 + 1, '\0');
    const unsigned long length = mysql_real_escape_string(
        conn_, escaped.data(), str.c_str(), static_cast<unsigned long>(str.size()));
    escaped.resize(length);
    return escaped;
}

DatabasePool& DatabasePool::Instance()
{
    static DatabasePool instance;
    return instance;
}

bool DatabasePool::Initialize(const std::string& host, uint16_t port, const std::string& user,
                              const std::string& password, const std::string& database, uint32_t pool_size)
{
    host_ = host;
    port_ = port;
    user_ = user;
    password_ = password;
    database_ = database;
    pool_size_ = pool_size;

    for (uint32_t i = 0; i < pool_size_; ++i)
    {
        auto conn = std::make_unique<DBConnection>();
        if (conn->Connect(host, port, user, password, database))
        {
            connections_.push_back(std::move(conn));
        }
        else
        {
            LOG_ERROR("Failed to create database connection {}", i);
        }
    }

    LOG_INFO("Database pool initialized with {} connections", connections_.size());
    return !connections_.empty();
}

void DatabasePool::Shutdown()
{
    connections_.clear();
    LOG_INFO("Database pool shutdown");
}

std::unique_ptr<DBConnection> DatabasePool::GetConnection()
{
    if (connections_.empty())
    {
        auto conn = std::make_unique<DBConnection>();
        if (conn->Connect(host_, port_, user_, password_, database_))
        {
            return conn;
        }
        return nullptr;
    }

    auto conn = std::move(connections_.back());
    connections_.pop_back();
    return conn;
}

void DatabasePool::ReturnConnection(std::unique_ptr<DBConnection> conn)
{
    if (connections_.size() < pool_size_)
    {
        connections_.push_back(std::move(conn));
    }
}