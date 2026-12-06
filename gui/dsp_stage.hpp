#pragma once
#include <condition_variable>
#include <deque>
#include <exception>
#include <functional>
#include <mutex>
#include <pthread.h>
#include <thread>
#include <utility>

namespace dmr {
// One ordered DSP stream per stage. The producer drains before closing its consumer.
template <class Block> class DspStage {
    std::mutex mutex;
    std::condition_variable changed;
    std::deque<Block> queue;
    bool closing = false;
    std::exception_ptr error;
    std::thread thread;
    void close()
    {
        {
            std::lock_guard<std::mutex> lock(mutex);
            closing = true;
        }
        changed.notify_all();
        if (thread.joinable()) {
            thread.join();
        }
    }

public:
    template <class Process>
    DspStage(const char* name, Process process)
        : thread([this, name, process = std::move(process)]() mutable {
              pthread_setname_np(pthread_self(), name);
              try {
                  for (;;) {
                      std::unique_lock<std::mutex> lock(mutex);
                      changed.wait(lock, [&] {
                          return closing || !queue.empty();
                      });
                      if (queue.empty()) {
                          return;
                      }
                      Block block = std::move(queue.front());
                      queue.pop_front();
                      lock.unlock();
                      changed.notify_one();
                      process(std::move(block));
                  }
              } catch (...) {
                  {
                      std::lock_guard<std::mutex> lock(mutex);
                      error = std::current_exception();
                  }
                  changed.notify_all();
              }
          })
    {
    }
    void push(Block block)
    {
        std::unique_lock<std::mutex> lock(mutex);
        changed.wait(lock, [&] {
            return error || queue.size() < 4;
        });
        if (error) {
            std::rethrow_exception(error);
        }
        queue.push_back(std::move(block));
        lock.unlock();
        changed.notify_one();
    }
    void finish()
    {
        close();
        if (error) {
            std::rethrow_exception(error);
        }
    }
    ~DspStage()
    {
        close();
    }
};
}
