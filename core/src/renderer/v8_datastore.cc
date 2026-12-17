#include "pengu.h"
#include "v8_wrapper.h"
#include "../utils/file_atomic.h"

#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>

// =============================================================================
// DataStore — on-disk JSON, XOR'd, persisted asynchronously.
//
// Reads (Load) run on the renderer's worker pool and return a Promise<string>.
// Writes (Save) are fire-and-forget: the renderer hands us a JSON blob, we
// stash it in a single-slot "pending" buffer and signal the writer thread.
// Multiple saves coalesce — only the most recent blob ever hits disk.
// Flush waits until the writer is idle (no pending blob + no in-flight write).
// =============================================================================

static void transform_data(void *data, size_t length)
{
    static const char key[] = "A5dgY6lz9fpG9kGNiH1mZ";
    const int key_length = sizeof(key) - 1;

    uint8_t *buffer = reinterpret_cast<uint8_t *>(data);
    for (size_t i = 0; i < length; i++)
        buffer[i] ^= static_cast<uint8_t>(key[i % key_length]);
}

// =============================================================================
// Writer thread — one persistent worker, single-slot pending buffer.
// =============================================================================

namespace ds_writer
{
    static std::mutex                mu;
    static std::condition_variable   cv;
    static std::string               pending;     // latest blob waiting to be written
    static bool                      has_pending = false;
    static bool                      writing = false; // a write is in flight on this thread
    static bool                      written = true;  // the last write reached disk
    static bool                      started = false;

    static void worker_loop()
    {
        for (;;)
        {
            std::string snapshot;
            {
                std::unique_lock<std::mutex> lock(mu);
                cv.wait(lock, [] { return has_pending; });
                snapshot = std::move(pending);
                has_pending = false;
                writing = true;
            }

            // XOR + write outside the lock so disk I/O doesn't block enqueue
            // of newer blobs (which will overwrite `pending` for next loop).
            // Temp file + rename, so a client killed mid-write keeps the old
            // store instead of a truncated one.
            bool ok = false;
            try
            {
                transform_data(snapshot.data(), snapshot.size());
                ok = file::write_file_atomic(
                    config::datastore_path(), snapshot.data(), snapshot.size());
            }
            catch (...) {} // e.g. bad_alloc / filesystem_error: a failed write, not a dead writer

            {
                std::lock_guard<std::mutex> lock(mu);
                writing = false;
                written = ok;
            }
            cv.notify_all(); // wake any flush() waiters
        }
    }

    static void ensure_started()
    {
        std::lock_guard<std::mutex> lock(mu);
        if (started) return;
        started = true;
        std::thread(worker_loop).detach();
    }

    void enqueue(std::string &&blob)
    {
        ensure_started();
        {
            std::lock_guard<std::mutex> lock(mu);
            pending = std::move(blob); // latest-wins: overwrite any unprocessed prior
            has_pending = true;
        }
        cv.notify_one();
    }

    /// Block until the writer has no pending blob and no in-flight write.
    /// @returns whether the last write reached disk.
    bool wait_idle()
    {
        std::unique_lock<std::mutex> lock(mu);
        cv.wait(lock, [] { return !has_pending && !writing; });
        return written;
    }
}

// =============================================================================
// V8 bindings
// =============================================================================

static V8Value *v8_load_datastore(V8Value *const args[], int argc)
{
    auto *task = new V8PromiseTask();
    auto *promise = task->promise();

    task->execute([task] {
        auto path = config::datastore_path();
        void *buffer = nullptr; size_t length = 0;

        // No file is an empty store. A file that is there but cannot be read
        // is an error: answering `{}` would let the next save overwrite it.
        if (file::is_file(path) && !file::read_file(path, &buffer, &length))
        {
            task->reject("the datastore is not read");
            return;
        }

        cef_string_t json{};
        if (buffer != nullptr)
        {
            transform_data(buffer, length);
            cef_string_from_utf8((char *)buffer, length, &json);
            free(buffer);
        }

        // The resolver owns the text by value: it is skipped when the page
        // has navigated away, and a raw pointer would then never be freed.
        std::u16string text = json.length ? std::u16string(reinterpret_cast<const char16_t *>(json.str), json.length) : u"{}";
        cef_string_clear(&json);

        task->resolve([text]() -> V8Value * {
            CefStr str(text);
            return V8Value::string(&str);
        });
    });

    return promise;
}

static V8Value *v8_save_datastore(V8Value *const args[], int argc)
{
    if (argc > 0 && args[0]->isString())
    {
        CefScopedStr js = args[0]->asString();
        if (!js.empty())
        {
            // Convert UTF-16 → UTF-8 once on the renderer thread, then hand
            // the bytes off to the writer. Latest-wins coalescing happens in
            // ds_writer::enqueue.
            cef_string_utf8_t utf8{};
            cef_string_to_utf8(js.str, js.length, &utf8);
            ds_writer::enqueue(std::string(utf8.str, utf8.length));
            cef_string_utf8_clear(&utf8);
        }
    }
    // Fire-and-forget — undefined to JS.
    return nullptr;
}

static V8Value *v8_flush_datastore(V8Value *const args[], int argc)
{
    auto *task = new V8PromiseTask();
    auto *promise = task->promise();

    task->execute([task] {
        if (ds_writer::wait_idle())
            task->resolve();
        else
            task->reject("the datastore is not written");
    });

    return promise;
}

V8HandlerFunctionEntry v8_DataStoreEntries[]
{
    { "LoadDataStore",  v8_load_datastore  },
    { "SaveDataStore",  v8_save_datastore  },
    { "FlushDataStore", v8_flush_datastore },
    { nullptr }
};
