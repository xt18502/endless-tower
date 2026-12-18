#include "DatabasePool.h"

#include "Logger.h"

#include <vector>

DBConnection::DBConnection() : conn_(nullptr), result_(nullptr), row_(nullptr)
{
}

DBConnection::~DBConnection()
{
    Close();
}

bool DBConnection::Connect(const std::string& host, uint16_t port, const std::string& user,
                           const std::string& password, const std::string& database)
{
    Close();

    conn_ = mysql_init(nullptr);
    if (!conn_)
    {
        last_error_ = "mysql_init failed";
        LOG_ERROR("Failed to initialize MySQL connection");
        return false;
    }

    // 断线自动重连，避免连接池中的空闲连接被服务端超时断开后不可用
    bool reconnect = true;
    mysql_options(conn_, MYSQL_OPT_RECONNECT, &reconnect);

    if (!mysql_real_connect(conn_, host.c_str(), user.c_str(), password.c_str(),
                            database.c_str(), port, nullptr, 0))
    {
        last_error_ = mysql_error(conn_);
        LOG_ERROR("Failed to connect to MySQL: {}", last_error_);
        Close();
        return false;
    }

    mysql_set_character_set(conn_, "utf8mb4");
    LOG_INFO("MySQL connection established");
    return true;
}

void DBConnection::Close()
{
    FreeResult();
    if (conn_)
    {
        mysql_close(conn_);
        conn_ = nullptr;
    }
}

bool DBConnection::Ping()
{
    if (!conn_) return false;
    return mysql_ping(conn_) == 0;
}

bool DBConnection::Execute(const std::string& sql)
{
    if (!conn_) return false;
    FreeResult();
    if (mysql_query(conn_, sql.c_str()) != 0)
    {
        last_error_ = mysql_error(conn_);
        LOG_ERROR("MySQL execute failed: {}, sql: {}", last_error_, sql);
        return false;
    }
    return true;
}

bool DBConnection::Query(const std::string& sql)
{
    if (!conn_) return false;
    FreeResult();
    if (mysql_query(conn_, sql.c_str()) != 0)
    {
        last_error_ = mysql_error(conn_);
        LOG_ERROR("MySQL query failed: {}, sql: {}", last_error_, sql);
        return false;
    }
    result_ = mysql_store_result(conn_);
    return true;
}

MYSQL_RES* DBConnection::GetResult()
{
    return result_;
}

bool DBConnection::NextRow()
{
    if (!result_) return false;
    row_ = mysql_fetch_row(result_);
    return row_ != nullptr;
}

void DBConnection::FreeResult()
{
    if (result_)
    {
        mysql_free_result(result_);
        result_ = nullptr;
    }
    row_ = nullptr;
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

std::string DBConnection::EscapeString(const std::string& str)
{
    if (!conn_) return std::string();
    // mysql_real_escape_string 最坏情况需要 2 * len + 1 字节
    std::vector<char> buffer(str.size() * 2 + 1, '\0');
    unsigned long length = mysql_real_escape_string(conn_, buffer.data(), str.c_str(),
                                                    static_cast<unsigned long>(str.size()));
    return std::string(buffer.data(), length);
}

void DBConnectionDeleter::operator()(DBConnection* conn) const
{
    if (conn)
    {
        DatabasePool::Instance().ReturnConnectionRaw(conn);
    }
}

DatabasePool& DatabasePool::Instance()
{
    static DatabasePool instance;
    return instance;
}

std::unique_ptr<DBConnection> DatabasePool::CreateConnection()
{
    auto conn = std::make_unique<DBConnection>();
    if (!conn->Connect(host_, port_, user_, password_, database_))
    {
        return nullptr;
    }
    return conn;
}

bool DatabasePool::Initialize(const std::string& host, uint16_t port, const std::string& user,
                              const std::string& password, const std::string& database, uint32_t pool_size)
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        host_ = host;
        port_ = port;
        user_ = user;
        password_ = password;
        database_ = database;
        pool_size_ = pool_size == 0 ? 1 : pool_size;
        total_created_ = 0;
        initialized_ = false;
        shutdown_ = false;
        connections_.clear();
    }

    std::vector<std::unique_ptr<DBConnection>> created;
    for (uint32_t i = 0; i < pool_size_; ++i)
    {
        auto conn = CreateConnection();
        if (conn)
        {
            created.push_back(std::move(conn));
        }
        else
        {
            LOG_ERROR("Failed to create database connection {}", i);
        }
    }

    std::lock_guard<std::mutex> lock(mutex_);
    total_created_ = static_cast<uint32_t>(created.size());
    connections_ = std::move(created);
    initialized_ = !connections_.empty();
    condition_.notify_all();

    LOG_INFO("Database pool initialized with {}/{} connections", connections_.size(), pool_size_);
    return initialized_;
}

void DatabasePool::Shutdown()
{
    std::lock_guard<std::mutex> lock(mutex_);
    shutdown_ = true;
    connections_.clear();
    total_created_ = 0;
    initialized_ = false;
    condition_.notify_all();
    LOG_INFO("Database pool shutdown");
}

DBConnectionPtr DatabasePool::GetConnection(std::chrono::milliseconds timeout)
{
    std::unique_lock<std::mutex> lock(mutex_);

    const bool ready = condition_.wait_for(lock, timeout, [this] {
        return shutdown_ || !connections_.empty() || total_created_ < pool_size_;
    });

    if (shutdown_)
    {
        return DBConnectionPtr(nullptr);
    }

    if (!ready)
    {
        LOG_WARN("Database pool exhausted, wait timeout");
        return DBConnectionPtr(nullptr);
    }

    if (!connections_.empty())
    {
        std::unique_ptr<DBConnection> conn = std::move(connections_.back());
        connections_.pop_back();
        lock.unlock();

        if (!conn->Ping())
        {
            LOG_WARN("Database connection lost, reconnecting");
            if (!conn->Connect(host_, port_, user_, password_, database_))
            {
                std::lock_guard<std::mutex> relock(mutex_);
                if (total_created_ > 0) --total_created_;
                condition_.notify_one();
                return DBConnectionPtr(nullptr);
            }
        }
        return DBConnectionPtr(conn.release());
    }

    if (total_created_ < pool_size_)
    {
        ++total_created_;
        lock.unlock();

        auto conn = CreateConnection();
        if (!conn)
        {
            std::lock_guard<std::mutex> relock(mutex_);
            if (total_created_ > 0) --total_created_;
            condition_.notify_one();
            return DBConnectionPtr(nullptr);
        }
        return DBConnectionPtr(conn.release());
    }

    return DBConnectionPtr(nullptr);
}

void DatabasePool::ReturnConnection(DBConnectionPtr conn)
{
    if (!conn) return;
    DBConnection* raw = conn.release();
    ReturnConnectionRaw(raw);
}

void DatabasePool::ReturnConnectionRaw(DBConnection* conn)
{
    if (!conn) return;

    std::lock_guard<std::mutex> lock(mutex_);
    if (shutdown_ || connections_.size() >= pool_size_)
    {
        if (total_created_ > 0) --total_created_;
        delete conn;
        condition_.notify_one();
        return;
    }

    connections_.emplace_back(conn);
    condition_.notify_one();
}

bool DatabasePool::IsInitialized() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return initialized_;
}

size_t DatabasePool::AvailableCount() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return connections_.size();
}

uint32_t DatabasePool::PoolSize() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return pool_size_;
}
