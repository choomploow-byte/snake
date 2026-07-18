#include "storage/StorageRuntime.h"

#include "diagnostics/Error.h"
#include "interpreter/Interpreter.h"
#include "json/Json.h"
#include "runtime/AsyncRuntime.h"
#include "sqlite3.h"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <list>
#include <mutex>
#include <sstream>
#include <unordered_map>

#ifdef _WIN32
#include <windows.h>
#endif

namespace snake::storage_runtime {

namespace {

[[noreturn]] void storageError(const SourceLocation& location, const std::string& message) {
    throw SnakeError(ErrorKind::Io, location, message, "storage");
}

void requireCount(const std::vector<Value>& args, std::size_t count,
                  const SourceLocation& location, const std::string& method) {
    if (args.size() != count) {
        throw SnakeError(ErrorKind::Runtime, location,
                         method + " expected " + std::to_string(count) + " argument(s).");
    }
}

std::string storageString(const Value& value, const SourceLocation& location,
                          const std::string& context) {
    if (value.type != ValueType::Str) {
        throw SnakeError(ErrorKind::Type, location,
                         context + " expected str, got " + value.typeName() + ".");
    }
    return std::get<std::string>(value.data);
}

Value fallbackValue(const NamedValues& named, const SourceLocation& location,
                    const std::string& method) {
    if (named.empty()) return Value::none();
    if (named.size() != 1 || !named.contains("fallback")) {
        throw SnakeError(ErrorKind::Syntax, location,
                         method + " accepts only the named argument fallback=.");
    }
    return named.at("fallback");
}

std::string readText(const std::filesystem::path& path, const SourceLocation& location) {
    std::ifstream input(path, std::ios::binary);
    if (!input) storageError(location, "Could not open storage file '" + path.string() + "'.");
    std::ostringstream text;
    text << input.rdbuf();
    return text.str();
}

void atomicWrite(const std::filesystem::path& path, const std::string& content,
                 const SourceLocation& location) {
    std::error_code error;
    if (path.has_parent_path()) std::filesystem::create_directories(path.parent_path(), error);
    if (error) storageError(location, "Could not create storage directory for '" + path.string() + "'.");
    const auto temporary = path.string() + ".tmp";
    {
        std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
        if (!output) storageError(location, "Could not write temporary storage file '" + temporary + "'.");
        output.write(content.data(), static_cast<std::streamsize>(content.size()));
        output.flush();
        if (!output) storageError(location, "Could not flush temporary storage file '" + temporary + "'.");
    }
#ifdef _WIN32
    if (!MoveFileExW(std::filesystem::path(temporary).c_str(), path.c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        std::filesystem::remove(temporary, error);
        storageError(location, "Could not atomically replace storage file '" + path.string() + "'.");
    }
#else
    std::filesystem::rename(temporary, path, error);
    if (error) storageError(location, "Could not atomically replace storage file '" + path.string() + "'.");
#endif
}

Value dictLookup(const Value& dictionaryValue, const std::string& key, Value fallback) {
    const auto dictionary = std::get<std::shared_ptr<ValueDictionary>>(dictionaryValue.data);
    const auto found = std::find_if(dictionary->entries.begin(), dictionary->entries.end(),
                                    [&](const auto& entry) { return entry.first == key; });
    return found == dictionary->entries.end() ? fallback : found->second;
}

void dictSet(Value& dictionaryValue, const std::string& key, Value value) {
    auto dictionary = std::get<std::shared_ptr<ValueDictionary>>(dictionaryValue.data);
    const auto found = std::find_if(dictionary->entries.begin(), dictionary->entries.end(),
                                    [&](const auto& entry) { return entry.first == key; });
    if (found == dictionary->entries.end()) dictionary->entries.emplace_back(key, std::move(value));
    else found->second = std::move(value);
}

bool dictRemove(Value& dictionaryValue, const std::string& key) {
    auto dictionary = std::get<std::shared_ptr<ValueDictionary>>(dictionaryValue.data);
    const auto found = std::find_if(dictionary->entries.begin(), dictionary->entries.end(),
                                    [&](const auto& entry) { return entry.first == key; });
    if (found == dictionary->entries.end()) return false;
    dictionary->entries.erase(found);
    return true;
}

void bindValue(sqlite3_stmt* statement, int index, const Value& value,
               const SourceLocation& location) {
    int result = SQLITE_OK;
    switch (value.type) {
    case ValueType::None: result = sqlite3_bind_null(statement, index); break;
    case ValueType::Bool: result = sqlite3_bind_int(statement, index, std::get<bool>(value.data) ? 1 : 0); break;
    case ValueType::Int: result = sqlite3_bind_int64(statement, index, std::get<std::int64_t>(value.data)); break;
    case ValueType::Float: result = sqlite3_bind_double(statement, index, std::get<double>(value.data)); break;
    case ValueType::Str: {
        const auto& text = std::get<std::string>(value.data);
        result = sqlite3_bind_text(statement, index, text.data(), static_cast<int>(text.size()), SQLITE_TRANSIENT);
        break;
    }
    case ValueType::List:
    case ValueType::Dict:
    case ValueType::Object: {
        const std::string text = json::stringify(value, location);
        result = sqlite3_bind_text(statement, index, text.data(), static_cast<int>(text.size()), SQLITE_TRANSIENT);
        break;
    }
    default:
        throw SnakeError(ErrorKind::Type, location,
                         "SQLite parameters support void, bool, int, float, str, list, dict, and object values.");
    }
    if (result != SQLITE_OK) storageError(location, "Could not bind a SQLite query parameter.");
}

Value columnValue(sqlite3_stmt* statement, int column) {
    switch (sqlite3_column_type(statement, column)) {
    case SQLITE_NULL: return Value::none();
    case SQLITE_INTEGER: return Value::integer(sqlite3_column_int64(statement, column));
    case SQLITE_FLOAT: return Value::floating(sqlite3_column_double(statement, column));
    case SQLITE_TEXT: {
        const auto* text = sqlite3_column_text(statement, column);
        const int bytes = sqlite3_column_bytes(statement, column);
        return Value::string(std::string(reinterpret_cast<const char*>(text), static_cast<std::size_t>(bytes)));
    }
    case SQLITE_BLOB: {
        const auto* data = static_cast<const unsigned char*>(sqlite3_column_blob(statement, column));
        const int bytes = sqlite3_column_bytes(statement, column);
        ValueList result;
        result.reserve(static_cast<std::size_t>(bytes));
        for (int index = 0; index < bytes; ++index) result.push_back(Value::integer(data[index]));
        return Value::list(std::move(result));
    }
    }
    return Value::none();
}

class SqliteDatabase final : public NativeResource,
                             public std::enable_shared_from_this<SqliteDatabase> {
public:
    SqliteDatabase(const std::filesystem::path& path, const SourceLocation& location) {
        const std::string text = path.string();
        const int flags = SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX;
        if (sqlite3_open_v2(text.c_str(), &database_, flags, nullptr) != SQLITE_OK) {
            const std::string message = database_ ? sqlite3_errmsg(database_) : "unknown SQLite error";
            if (database_) sqlite3_close_v2(database_);
            database_ = nullptr;
            storageError(location, "Could not open SQLite database: " + message);
        }
        sqlite3_busy_timeout(database_, 10000);
    }

    ~SqliteDatabase() override { close(); }
    std::string kind() const override { return "sqlite_database"; }

    Value invoke(Interpreter&, std::string_view method, const std::vector<Value>& args,
                 const NamedValues& named, const SourceLocation& location) override {
        if (!named.empty()) throw SnakeError(ErrorKind::Syntax, location, "SQLite methods do not accept named arguments.");
        if (method == "execute" || method == "query") {
            requireCount(args, 2, location, "sqlite_database." + std::string(method));
            const std::string sql = storageString(args[0], location, "SQLite SQL");
            if (args[1].type != ValueType::List) throw SnakeError(ErrorKind::Type, location, "SQLite parameters expected list.");
            return method == "execute" ? execute(sql, args[1], false, location)
                                       : execute(sql, args[1], true, location);
        }
        if (method == "start_execute" || method == "start_query") {
            requireCount(args, 2, location, "sqlite_database." + std::string(method));
            const std::string sql = storageString(args[0], location, "SQLite SQL");
            if (args[1].type != ValueType::List) throw SnakeError(ErrorKind::Type, location, "SQLite parameters expected list.");
            const Value params = args[1];
            const bool rows = method == "start_query";
            const auto self = shared_from_this();
            return async::start([self, sql, params, rows, location] {
                return self->execute(sql, params, rows, location);
            }, location, [self] { (void)self; });
        }
        if (method == "is_open") {
            requireCount(args, 0, location, "sqlite_database.is_open");
            std::lock_guard lock(mutex_);
            return Value::boolean(database_ != nullptr);
        }
        if (method == "close") {
            requireCount(args, 0, location, "sqlite_database.close");
            close();
            return Value::none();
        }
        throw SnakeError(ErrorKind::Name, location,
                         "sqlite_database has no method '" + std::string(method) + "'.");
    }

    void close() noexcept override {
        std::lock_guard lock(mutex_);
        if (database_) {
            sqlite3_close_v2(database_);
            database_ = nullptr;
        }
    }

private:
    Value execute(const std::string& sql, const Value& parameters, bool rows,
                  const SourceLocation& location) {
        std::lock_guard lock(mutex_);
        if (!database_) storageError(location, "SQLite database is closed.");
        sqlite3_stmt* rawStatement = nullptr;
        if (sqlite3_prepare_v2(database_, sql.c_str(), static_cast<int>(sql.size()),
                               &rawStatement, nullptr) != SQLITE_OK) {
            storageError(location, "SQLite prepare failed: " + std::string(sqlite3_errmsg(database_)));
        }
        struct StatementGuard {
            sqlite3_stmt* value;
            ~StatementGuard() { sqlite3_finalize(value); }
        } guard{rawStatement};
        const auto values = std::get<std::shared_ptr<ValueList>>(parameters.data);
        if (sqlite3_bind_parameter_count(rawStatement) != static_cast<int>(values->size())) {
            storageError(location, "SQLite parameter count does not match the SQL placeholders.");
        }
        for (std::size_t index = 0; index < values->size(); ++index) {
            bindValue(rawStatement, static_cast<int>(index + 1), (*values)[index], location);
        }
        ValueList resultRows;
        int result = SQLITE_OK;
        while ((result = sqlite3_step(rawStatement)) == SQLITE_ROW) {
            if (!rows) continue;
            Value row = Value::dictionary();
            auto dictionary = std::get<std::shared_ptr<ValueDictionary>>(row.data);
            const int columns = sqlite3_column_count(rawStatement);
            for (int column = 0; column < columns; ++column) {
                dictionary->entries.emplace_back(sqlite3_column_name(rawStatement, column),
                                                 columnValue(rawStatement, column));
            }
            resultRows.push_back(std::move(row));
        }
        if (result != SQLITE_DONE) {
            storageError(location, "SQLite operation failed: " + std::string(sqlite3_errmsg(database_)));
        }
        return rows ? Value::list(std::move(resultRows))
                    : Value::integer(sqlite3_changes(database_));
    }

    std::mutex mutex_;
    sqlite3* database_ = nullptr;
};

class KvStore final : public NativeResource,
                      public std::enable_shared_from_this<KvStore> {
public:
    KvStore(std::filesystem::path path, const SourceLocation& location)
        : path_(std::move(path)), values_(Value::dictionary()) {
        if (std::filesystem::exists(path_)) {
            values_ = json::parse(readText(path_, location), location);
            if (values_.type != ValueType::Dict) storageError(location, "KV storage file must contain a JSON object.");
        }
    }

    std::string kind() const override { return "kv_store"; }

    Value invoke(Interpreter&, std::string_view method, const std::vector<Value>& args,
                 const NamedValues& named, const SourceLocation& location) override {
        std::lock_guard lock(mutex_);
        if (!open_) storageError(location, "KV store is closed.");
        if (method == "set") {
            if (!named.empty()) throw SnakeError(ErrorKind::Syntax, location, "kv_store.set has no named arguments.");
            requireCount(args, 2, location, "kv_store.set");
            dictSet(values_, storageString(args[0], location, "KV key"), args[1]);
            save(location);
            return Value::none();
        }
        if (method == "get") {
            requireCount(args, 1, location, "kv_store.get");
            return dictLookup(values_, storageString(args[0], location, "KV key"),
                              fallbackValue(named, location, "kv_store.get"));
        }
        if (method == "remove") {
            if (!named.empty()) throw SnakeError(ErrorKind::Syntax, location, "kv_store.remove has no named arguments.");
            requireCount(args, 1, location, "kv_store.remove");
            const bool removed = dictRemove(values_, storageString(args[0], location, "KV key"));
            if (removed) save(location);
            return Value::boolean(removed);
        }
        if (method == "is_open") return Value::boolean(open_);
        if (method == "close") { open_ = false; return Value::none(); }
        throw SnakeError(ErrorKind::Name, location,
                         "kv_store has no method '" + std::string(method) + "'.");
    }

    void close() noexcept override { std::lock_guard lock(mutex_); open_ = false; }

private:
    void save(const SourceLocation& location) {
        atomicWrite(path_, json::stringify(values_, location, true), location);
    }

    std::mutex mutex_;
    std::filesystem::path path_;
    Value values_;
    bool open_ = true;
};

class JsonFile final : public NativeResource {
public:
    explicit JsonFile(std::filesystem::path path) : path_(std::move(path)) {}
    std::string kind() const override { return "json_file"; }

    Value invoke(Interpreter&, std::string_view method, const std::vector<Value>& args,
                 const NamedValues& named, const SourceLocation& location) override {
        std::lock_guard lock(mutex_);
        if (!open_) storageError(location, "JSON file store is closed.");
        if (method == "load") {
            requireCount(args, 0, location, "json_file.load");
            if (!std::filesystem::exists(path_)) return fallbackValue(named, location, "json_file.load");
            if (!named.empty()) (void)fallbackValue(named, location, "json_file.load");
            return json::parse(readText(path_, location), location);
        }
        if (method == "save") {
            if (!named.empty()) throw SnakeError(ErrorKind::Syntax, location, "json_file.save has no named arguments.");
            requireCount(args, 1, location, "json_file.save");
            atomicWrite(path_, json::stringify(args[0], location, true), location);
            return Value::none();
        }
        if (method == "is_open") return Value::boolean(open_);
        if (method == "close") { open_ = false; return Value::none(); }
        throw SnakeError(ErrorKind::Name, location,
                         "json_file has no method '" + std::string(method) + "'.");
    }

    void close() noexcept override { std::lock_guard lock(mutex_); open_ = false; }

private:
    std::mutex mutex_;
    std::filesystem::path path_;
    bool open_ = true;
};

class Cache final : public NativeResource {
public:
    Cache(std::size_t maxEntries, double ttlSeconds)
        : maxEntries_(maxEntries),
          ttl_(std::chrono::duration_cast<std::chrono::steady_clock::duration>(
              std::chrono::duration<double>(ttlSeconds))) {}
    std::string kind() const override { return "cache"; }

    Value invoke(Interpreter&, std::string_view method, const std::vector<Value>& args,
                 const NamedValues& named, const SourceLocation& location) override {
        std::lock_guard lock(mutex_);
        prune();
        if (method == "set") {
            if (!named.empty()) throw SnakeError(ErrorKind::Syntax, location, "cache.set has no named arguments.");
            requireCount(args, 2, location, "cache.set");
            const std::string key = storageString(args[0], location, "cache key");
            entries_.erase(key);
            entries_[key] = Entry{args[1], std::chrono::steady_clock::now() + ttl_, ++sequence_};
            evict();
            return Value::none();
        }
        if (method == "get") {
            requireCount(args, 1, location, "cache.get");
            const auto found = entries_.find(storageString(args[0], location, "cache key"));
            if (found == entries_.end()) return fallbackValue(named, location, "cache.get");
            found->second.sequence = ++sequence_;
            return found->second.value;
        }
        if (method == "contains") {
            if (!named.empty()) throw SnakeError(ErrorKind::Syntax, location, "cache.contains has no named arguments.");
            requireCount(args, 1, location, "cache.contains");
            return Value::boolean(entries_.contains(storageString(args[0], location, "cache key")));
        }
        if (method == "remove") {
            if (!named.empty()) throw SnakeError(ErrorKind::Syntax, location, "cache.remove has no named arguments.");
            requireCount(args, 1, location, "cache.remove");
            return Value::boolean(entries_.erase(storageString(args[0], location, "cache key")) != 0);
        }
        if (method == "clear" || method == "close") {
            if (!args.empty() || !named.empty()) throw SnakeError(ErrorKind::Runtime, location, "cache." + std::string(method) + " expected 0 arguments.");
            entries_.clear();
            return Value::none();
        }
        if (method == "size") {
            if (!args.empty() || !named.empty()) throw SnakeError(ErrorKind::Runtime, location, "cache.size expected 0 arguments.");
            return Value::integer(static_cast<std::int64_t>(entries_.size()));
        }
        throw SnakeError(ErrorKind::Name, location,
                         "cache has no method '" + std::string(method) + "'.");
    }

    void close() noexcept override { std::lock_guard lock(mutex_); entries_.clear(); }

private:
    struct Entry {
        Value value;
        std::chrono::steady_clock::time_point expires;
        std::uint64_t sequence = 0;
    };

    void prune() {
        const auto now = std::chrono::steady_clock::now();
        std::erase_if(entries_, [&](const auto& item) { return item.second.expires <= now; });
    }

    void evict() {
        while (entries_.size() > maxEntries_) {
            const auto oldest = std::min_element(entries_.begin(), entries_.end(),
                [](const auto& left, const auto& right) { return left.second.sequence < right.second.sequence; });
            entries_.erase(oldest);
        }
    }

    std::mutex mutex_;
    std::size_t maxEntries_;
    std::chrono::steady_clock::duration ttl_;
    std::uint64_t sequence_ = 0;
    std::unordered_map<std::string, Entry> entries_;
};

} // namespace

Value openSqlite(const std::filesystem::path& path, const SourceLocation& location) {
    return Value::native(std::make_shared<SqliteDatabase>(path, location));
}

Value openKv(const std::filesystem::path& path, const SourceLocation& location) {
    return Value::native(std::make_shared<KvStore>(path, location));
}

Value openJsonFile(const std::filesystem::path& path, const SourceLocation&) {
    return Value::native(std::make_shared<JsonFile>(path));
}

Value createCache(std::int64_t maxEntries, double ttlSeconds,
                  const SourceLocation& location) {
    if (maxEntries < 1 || maxEntries > 1000000 || ttlSeconds <= 0.0 || ttlSeconds > 31536000.0) {
        throw SnakeError(ErrorKind::Runtime, location,
                         "cache.create expects 1..1000000 entries and a TTL from 0 through 31536000 seconds.");
    }
    return Value::native(std::make_shared<Cache>(static_cast<std::size_t>(maxEntries), ttlSeconds));
}

} // namespace snake::storage_runtime
