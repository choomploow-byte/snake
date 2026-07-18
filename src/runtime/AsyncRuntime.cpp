#include "runtime/AsyncRuntime.h"

#include "diagnostics/Error.h"

#include <algorithm>
#include <condition_variable>
#include <cstdlib>
#include <deque>
#include <mutex>
#include <thread>

namespace snake::async {

namespace {

constexpr std::size_t kDefaultWorkers = 4;
constexpr std::size_t kMaxWorkers = 32;
constexpr std::size_t kMaxQueued = 128;

std::mutex poolMutex;
std::condition_variable poolCondition;
std::deque<std::shared_ptr<Awaitable>> queue;
std::vector<std::thread> workers;
bool stopping = false;

std::size_t configuredWorkerCount() {
    const char* raw = std::getenv("SNAKE_WORKER_THREADS");
    if (!raw || !*raw) return kDefaultWorkers;
    try {
        const auto count = static_cast<std::size_t>(std::stoul(raw));
        return std::clamp(count, std::size_t{1}, kMaxWorkers);
    } catch (...) {
        return kDefaultWorkers;
    }
}

void workerLoop() {
    while (true) {
        std::shared_ptr<Awaitable> awaitable;
        {
            std::unique_lock lock(poolMutex);
            poolCondition.wait(lock, [] { return stopping || !queue.empty(); });
            if (stopping && queue.empty()) return;
            awaitable = std::move(queue.front());
            queue.pop_front();
        }
        runWork(awaitable);
    }
}

void ensureWorkers() {
    std::lock_guard lock(poolMutex);
    if (!workers.empty()) return;
    stopping = false;
    const auto count = configuredWorkerCount();
    workers.reserve(count);
    for (std::size_t i = 0; i < count; ++i) workers.emplace_back(workerLoop);
}

void requireNoArguments(const std::vector<Value>& args, const NamedValues& named,
                        const SourceLocation& location, std::string_view method) {
    if (!args.empty() || !named.empty()) {
        throw SnakeError(ErrorKind::Runtime, location,
                         "awaitable." + std::string(method) + " expected 0 arguments.");
    }
}

} // namespace

Awaitable::Awaitable(Work work, Cleanup cleanup, SourceLocation location)
    : work_(std::move(work)), cleanup_(std::move(cleanup)),
      location_(std::move(location)), result_(Value::none()) {}

Awaitable::~Awaitable() {
    close();
}

Value Awaitable::invoke(Interpreter&, std::string_view method,
                        const std::vector<Value>& args, const NamedValues& named,
                        const SourceLocation& location) {
    if (method == "is_done") {
        requireNoArguments(args, named, location, method);
        return Value::boolean(isDone());
    }
    if (method == "cancel") {
        requireNoArguments(args, named, location, method);
        cancel();
        return Value::none();
    }
    if (method == "result") {
        requireNoArguments(args, named, location, method);
        return await(location);
    }
    throw SnakeError(ErrorKind::Name, location,
                     "awaitable has no method '" + std::string(method) + "'.");
}

bool Awaitable::isDone() const {
    std::lock_guard lock(mutex_);
    return done_;
}

bool Awaitable::isCancelled() const {
    std::lock_guard lock(mutex_);
    return cancelled_;
}

Value Awaitable::await(const SourceLocation& location) {
    std::unique_lock lock(mutex_);
    condition_.wait(lock, [&] { return done_; });
    if (cancelled_) {
        throw SnakeError(ErrorKind::ExplicitFailure, location,
                         "Awaitable operation was cancelled.", "cancelled");
    }
    if (error_) std::rethrow_exception(error_);
    return result_;
}

void Awaitable::cancel() {
    Cleanup cleanup;
    {
        std::lock_guard lock(mutex_);
        if (done_) return;
        cancelled_ = true;
        done_ = true;
        work_ = {};
        if (!cleanupRan_) {
            cleanupRan_ = true;
            cleanup = cleanup_;
        }
    }
    if (cleanup) cleanup();
    condition_.notify_all();
}

void Awaitable::close() noexcept {
    try {
        cancel();
    } catch (...) {
    }
}

void runWork(const std::shared_ptr<Awaitable>& awaitable) {
    Awaitable::Work work;
    {
        std::lock_guard lock(awaitable->mutex_);
        if (awaitable->done_ || awaitable->cancelled_) return;
        awaitable->running_ = true;
        work = std::move(awaitable->work_);
    }

    Value result = Value::none();
    std::exception_ptr error;
    try {
        result = work();
    } catch (...) {
        error = std::current_exception();
    }

    {
        std::lock_guard lock(awaitable->mutex_);
        if (!awaitable->cancelled_) {
            awaitable->result_ = std::move(result);
            awaitable->error_ = std::move(error);
            awaitable->done_ = true;
        }
        awaitable->running_ = false;
    }
    awaitable->condition_.notify_all();
}

Value start(Awaitable::Work work, const SourceLocation& location,
            Awaitable::Cleanup cleanup) {
    if (!work) {
        throw SnakeError(ErrorKind::Internal, location,
                         "Cannot create an awaitable without native work.");
    }
    ensureWorkers();
    auto awaitable = std::make_shared<Awaitable>(std::move(work), std::move(cleanup), location);
    {
        std::lock_guard lock(poolMutex);
        if (queue.size() >= kMaxQueued) {
            throw SnakeError(ErrorKind::Runtime, location,
                             "The native worker queue is full; await or cancel existing operations.");
        }
        queue.push_back(awaitable);
    }
    poolCondition.notify_one();
    return Value::native(std::move(awaitable));
}

std::shared_ptr<Awaitable> requireAwaitable(const Value& value,
                                            const SourceLocation& location,
                                            const std::string& context) {
    if (value.type != ValueType::Native) {
        throw SnakeError(ErrorKind::Type, location,
                         context + " expected an awaitable, got " + value.typeName() + ".");
    }
    const auto resource = std::get<std::shared_ptr<NativeResource>>(value.data);
    const auto awaitable = std::dynamic_pointer_cast<Awaitable>(resource);
    if (!awaitable) {
        throw SnakeError(ErrorKind::Type, location,
                         context + " expected an awaitable, got " +
                             (resource ? resource->kind() : std::string("closed native resource")) + ".");
    }
    return awaitable;
}

Value await(const Value& value, const SourceLocation& location) {
    return requireAwaitable(value, location, "task.await")->await(location);
}

Value awaitAll(const Value& values, const SourceLocation& location) {
    if (values.type != ValueType::List) {
        throw SnakeError(ErrorKind::Type, location,
                         "task.await_all expected list, got " + values.typeName() + ".");
    }
    const auto list = std::get<std::shared_ptr<ValueList>>(values.data);
    ValueList results;
    results.reserve(list->size());
    for (const auto& value : *list) {
        results.push_back(await(value, location));
    }
    return Value::list(std::move(results));
}

Value awaitAny(const Value& values, const SourceLocation& location) {
    if (values.type != ValueType::List) {
        throw SnakeError(ErrorKind::Type, location,
                         "task.await_any expected list, got " + values.typeName() + ".");
    }
    const auto list = std::get<std::shared_ptr<ValueList>>(values.data);
    if (list->empty()) {
        throw SnakeError(ErrorKind::Runtime, location,
                         "task.await_any requires at least one awaitable.");
    }
    std::vector<std::shared_ptr<Awaitable>> awaitables;
    awaitables.reserve(list->size());
    for (const auto& value : *list) {
        awaitables.push_back(requireAwaitable(value, location, "task.await_any"));
    }
    while (true) {
        for (const auto& awaitable : awaitables) {
            if (awaitable->isDone()) return awaitable->await(location);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}

void cancel(const Value& value, const SourceLocation& location) {
    requireAwaitable(value, location, "task.cancel")->cancel();
}

std::size_t workerCount() {
    ensureWorkers();
    std::lock_guard lock(poolMutex);
    return workers.size();
}

void shutdown() {
    {
        std::lock_guard lock(poolMutex);
        stopping = true;
        for (const auto& awaitable : queue) awaitable->cancel();
        queue.clear();
    }
    poolCondition.notify_all();
    for (auto& worker : workers) {
        if (worker.joinable()) worker.join();
    }
    {
        std::lock_guard lock(poolMutex);
        workers.clear();
        stopping = false;
    }
}

} // namespace snake::async
