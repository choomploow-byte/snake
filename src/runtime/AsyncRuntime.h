#pragma once

#include "runtime/Value.h"

#include <chrono>
#include <condition_variable>
#include <exception>
#include <functional>
#include <memory>
#include <mutex>
#include <vector>

namespace snake::async {

class Awaitable final : public NativeResource,
                        public std::enable_shared_from_this<Awaitable> {
public:
    using Work = std::function<Value()>;
    using Cleanup = std::function<void()>;

    Awaitable(Work work, Cleanup cleanup, SourceLocation location);
    ~Awaitable() override;

    std::string kind() const override { return "awaitable"; }
    Value invoke(Interpreter& interpreter, std::string_view method,
                 const std::vector<Value>& args, const NamedValues& named,
                 const SourceLocation& location) override;

    bool isDone() const;
    bool isCancelled() const;
    Value await(const SourceLocation& location);
    void cancel();
    void close() noexcept override;

private:
    friend Value start(Work work, const SourceLocation& location, Cleanup cleanup);
    friend void runWork(const std::shared_ptr<Awaitable>& awaitable);

    mutable std::mutex mutex_;
    std::condition_variable condition_;
    Work work_;
    Cleanup cleanup_;
    SourceLocation location_;
    Value result_;
    std::exception_ptr error_;
    bool running_ = false;
    bool done_ = false;
    bool cancelled_ = false;
    bool cleanupRan_ = false;
};

Value start(Awaitable::Work work, const SourceLocation& location,
            Awaitable::Cleanup cleanup = {});
std::shared_ptr<Awaitable> requireAwaitable(const Value& value,
                                            const SourceLocation& location,
                                            const std::string& context);
Value await(const Value& value, const SourceLocation& location);
Value awaitAll(const Value& values, const SourceLocation& location);
Value awaitAny(const Value& values, const SourceLocation& location);
void cancel(const Value& value, const SourceLocation& location);
std::size_t workerCount();
void shutdown();

} // namespace snake::async
