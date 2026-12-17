#pragma once

#include "platform.h"
#include <stdint.h>
#include <string.h>
#include <mutex>

#if OS_WIN
#include <windows.h>
#elif OS_MAC
#include <mach/mach_init.h>
#include <mach/mach_vm.h>
#include <sys/mman.h>
#include <dlfcn.h>
#endif

namespace hook
{
    template <typename>
    class Hook;

#if OS_WIN
    // Windows hooks change no code that still has to run.
    //
    // A function another module imports is hooked in that module's import
    // table: the slot holding the function's address is pointed at the hook
    // instead. The original is the address the slot held, so calling it
    // writes nothing and takes no lock, and it stays hooked while it runs.
    // One slot is one aligned pointer, so a thread calling through it sees
    // either the function or the hook, never half of each.
    //
    // Only callers that go through an import table are seen. That is every
    // caller core cares about: LeagueClientUx.exe and its renderer import the
    // cef_* functions from libcef.dll, and the exe and libcef.dll import
    // CreateProcessW, ShowWindow and SetWindowPos. A call that looked the
    // function up with GetProcAddress, or one made inside the function's own
    // module, is not hooked.
    //
    // A function that is not imported, and whose own work is not wanted at
    // all, is made to return zero at once (return_zero).

    // The modules whose imports are hooked: the process's exe and libcef.dll.
    // Neither is ever unloaded.
    inline void callers(HMODULE out[2])
    {
        out[0] = GetModuleHandleW(nullptr);
        out[1] = GetModuleHandleA(LIBCEF_MODULE_NAME);
    }

    // Point every import slot of `module` that holds `from` at `to`.
    // Returns how many slots were changed.
    inline int swap_imports(HMODULE module, void *from, void *to)
    {
        if (!module)
            return 0;

        auto base = reinterpret_cast<uint8_t *>(module);
        auto dos = reinterpret_cast<IMAGE_DOS_HEADER *>(base);
        if (dos->e_magic != IMAGE_DOS_SIGNATURE)
            return 0;
        auto nt = reinterpret_cast<IMAGE_NT_HEADERS *>(base + dos->e_lfanew);
        if (nt->Signature != IMAGE_NT_SIGNATURE)
            return 0;
        auto &dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
        if (!dir.VirtualAddress)
            return 0;

        int swapped = 0;
        auto import = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR *>(base + dir.VirtualAddress);
        for (; import->Name && import->FirstThunk; import++)
        {
            // The loader has filled these with addresses; the list ends at null.
            auto slot = reinterpret_cast<void **>(base + import->FirstThunk);
            for (; *slot; slot++)
            {
                if (*slot != from)
                    continue;

                // Import tables are read-only once the loader is done.
                DWORD protect;
                if (!VirtualProtect(slot, sizeof(*slot), PAGE_READWRITE, &protect))
                    continue;
                InterlockedExchangePointer(slot, to);
                VirtualProtect(slot, sizeof(*slot), protect, &protect);
                swapped++;
            }
        }
        return swapped;
    }

    // Make the function at `func` return zero at once: `xor eax, eax; ret`.
    // For a function that is not imported and whose result is 32 bits or
    // none. Call it before anything can be running the function.
    inline bool return_zero(void *func)
    {
        static const uint8_t code[] = { 0x31, 0xC0, 0xC3 };

        DWORD protect;
        if (!func || !VirtualProtect(func, sizeof(code), PAGE_EXECUTE_READWRITE, &protect))
            return false;
        memcpy(func, code, sizeof(code));
        VirtualProtect(func, sizeof(code), protect, &protect);
        FlushInstructionCache(GetCurrentProcess(), func, sizeof(code));
        return true;
    }

    template <typename R, typename... Args>
    class Hook<R (*)(Args...)>
    {
    public:
        using Fn = R (*)(Args...);

        // Hook `orig` wherever the exe or libcef.dll imports it. False, with
        // nothing changed, when neither does.
        bool hook(Fn orig, Fn hook)
        {
            if (!orig || !hook || orig_)
                return false;

            // Stored before the first slot changes: the hook can run, and
            // call the original, as soon as one has.
            orig_ = orig;

            HMODULE modules[2];
            callers(modules);
            int swapped = 0;
            for (HMODULE module : modules)
                swapped += swap_imports(module, (void *)orig, (void *)hook);

            if (!swapped)
                orig_ = nullptr;
            return swapped != 0;
        }

        bool hook(const char *lib, const char *proc, Fn hook)
        {
            if (HMODULE mod = GetModuleHandleA(lib))
                if (Fn orig = reinterpret_cast<Fn>(GetProcAddress(mod, proc)))
                    return this->hook(orig, hook);
            return false;
        }

        // The original.
        R operator()(Args... args)
        {
            return orig_(args...);
        }

    protected:
        Fn orig_ = nullptr;
    };
#elif OS_MAC
    // macOS patches the function itself, and swaps the patch out for the
    // original bytes around each call of the original, under a lock.
    struct Shellcode
    {
#if OS_WIN
        uint8_t opcodes[12];
#elif OS_MAC
        uint8_t opcodes[16];
#endif
        Shellcode(intptr_t addr)
        {
            memset(opcodes, 0, sizeof(opcodes));
#if OS_WIN
            // movabs rax [addr]
            opcodes[0] = 0x48;
            opcodes[1] = 0xB8;
            memcpy(&opcodes[2], &addr, sizeof(intptr_t));
            // jmp rax
            opcodes[10] = 0xFF;
            opcodes[11] = 0xE0;
#elif OS_MAC
            // jmp qword ptr [rip + offset] ; pad 2
            opcodes[0] = 0xFF;
            opcodes[1] = 0x25;
            memset(&opcodes[2], 0, sizeof(int32_t));
            memcpy(&opcodes[6], &addr, sizeof(intptr_t));
#endif
        }
    };

    struct Restorable
    {
        Restorable(void *func, const void *code, size_t size)
            : func_(func), size_(size), backup_(new uint8_t[size])
        {
            memcpy(backup_, func, size);
            memcpy_safe(func, code, size);
        }

        ~Restorable()
        {
            memcpy_safe(func_, backup_, size_);
            delete[] backup_;
        }

        Restorable swap()
        {
            return Restorable(func_, backup_, size_);
        }

    private:
        void *func_;
        uint8_t *backup_;
        size_t size_;

        static bool memcpy_safe(void *dst, const void *src, size_t size)
        {
#if OS_WIN
            DWORD op;
            BOOL success = VirtualProtect(dst, size, PAGE_EXECUTE_READWRITE, &op);
            if (success == 0)
                return false;
            memcpy(dst, src, size);
            success = VirtualProtect(dst, size, op, &op);
            return success != 0;
#elif OS_MAC
            kern_return_t kr;
            kr = mach_vm_protect(mach_task_self(),
                                 (mach_vm_address_t)dst, (mach_vm_size_t)size,
                                 FALSE, VM_PROT_READ | VM_PROT_WRITE | VM_PROT_EXECUTE | VM_PROT_COPY);
            if (kr != KERN_SUCCESS)
                return false;

            kr = mach_vm_write(mach_task_self(),
                               (mach_vm_address_t)dst, (vm_offset_t)src, size);
            if (kr != KERN_SUCCESS)
                return false;

            kr = mach_vm_protect(mach_task_self(),
                                 (mach_vm_address_t)dst, (mach_vm_size_t)size,
                                 FALSE, VM_PROT_READ | VM_PROT_EXECUTE);
            return kr == KERN_SUCCESS;
#endif
        }
    };

    template <typename R, typename... Args>
    class Hook<R (*)(Args...)>
    {
    public:
        using Fn = R (*)(Args...);

        ~Hook()
        {
            if (rest_)
            {
                std::lock_guard<std::mutex> _l(mutex_);
                {
                    delete rest_;
                }
            }
        }

        bool hook(Fn orig, Fn hook)
        {
            if (!orig || !hook)
                return false;

            orig_ = orig;
            Shellcode code(reinterpret_cast<intptr_t>(hook));
            rest_ = new Restorable((void *)orig, code.opcodes, sizeof(code.opcodes));
            return true;
        }

        bool hook(const char *lib, const char *proc, Fn hook)
        {
#if OS_WIN
            if (HMODULE mod = GetModuleHandleA(lib))
                if (Fn orig = reinterpret_cast<Fn>(GetProcAddress(mod, proc)))
#elif OS_MAC
            if (void *mod = dlopen(lib, RTLD_NOLOAD | RTLD_LAZY))
                if (Fn orig = reinterpret_cast<Fn>(dlsym(mod, proc)))
#endif
                    return this->hook(orig, hook);
            return false;
        }

        R operator()(Args... args)
        {
            std::lock_guard<std::mutex> _l(mutex_);
            {
                Restorable _t = rest_->swap();
                {
                    return orig_(args...);
                }
            }
        }

    protected:
        Fn orig_ = nullptr;
        Restorable *rest_ = nullptr;
        std::mutex mutex_;
    };
#endif
}
