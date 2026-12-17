#include "pengu.h"

#if OS_MAC
#include <sys/stat.h>
#include <unistd.h>
#include <dirent.h>
#endif

bool file::is_symlink(const path &path)
{
#if OS_WIN
    DWORD attr = GetFileAttributesW(path.wstring().c_str());

    if (attr == INVALID_FILE_ATTRIBUTES)
        return false;

    return attr & FILE_ATTRIBUTE_REPARSE_POINT;
#elif OS_MAC
    // lstat, not stat: stat follows the link and would report the target's
    // type, so every symlink would answer false. PluginFS's sandbox relies on
    // this being accurate at every path component.
    struct stat buffer;
    if (lstat(path.string().c_str(), &buffer) == 0)
        return S_ISLNK(buffer.st_mode);

    return false;
#endif
}

bool file::is_dir(const path &path)
{
#if OS_WIN
    DWORD attr = GetFileAttributesW(path.wstring().c_str());
    if (attr == INVALID_FILE_ATTRIBUTES)
        return false;
    return attr & FILE_ATTRIBUTE_DIRECTORY;
#elif OS_MAC
    struct stat buffer;
    if (stat(path.string().c_str(), &buffer) == 0) {
        return S_ISDIR(buffer.st_mode);
    }
    return false;
#endif
}

bool file::is_file(const path &path)
{
#if OS_WIN
    DWORD attr = GetFileAttributesW(path.wstring().c_str());
    if (attr == INVALID_FILE_ATTRIBUTES)
        return false;
    return !(attr & FILE_ATTRIBUTE_DIRECTORY);
#elif OS_MAC
    struct stat buffer;
    if (stat(path.string().c_str(), &buffer) == 0) {
        return S_ISREG(buffer.st_mode);
    }
    return false;
#endif
}

bool file::read_file(const path &path, void **buffer, size_t *length)
{
#if OS_WIN
    FILE* fp = _wfopen(path.c_str(), L"rb");
#else
    FILE* fp = fopen(path.c_str(), "rb");
#endif
    if (fp != nullptr)
    {
        fseek(fp, 0, SEEK_END);
        long size = ftell(fp);
        fseek(fp, 0, SEEK_SET);

        // A failed size or short read is a failed read, not a shorter file.
        void *data = size >= 0 ? malloc(size + 1) : nullptr;
        if (data == nullptr || fread(data, 1, size, fp) != (size_t)size)
        {
            free(data);
            fclose(fp);
            return false;
        }

        reinterpret_cast<uint8_t *>(data)[size] = '\0';
        *buffer = data;
        if (length) *length = size;

        fclose(fp);
        return true;
    }

    return false;
}

bool file::write_file(const path &path, const void *buffer, size_t length)
{
#if OS_WIN
    FILE *fp = _wfopen(path.c_str(), L"wb");
#else
    FILE *fp = fopen(path.c_str(), "wb");
#endif

    if (fp != nullptr)
    {
        fwrite(buffer, 1, length, fp);
        fclose(fp);
        return true;
    }

    return false;
}

std::vector<path> file::read_dir(const path &dir)
{
    std::vector<path> files;
    files.clear();

#if OS_WIN
    std::wstring target = dir.wstring() + L"\\*";
    WIN32_FIND_DATAW fd;
    HANDLE hFind = FindFirstFileW(target.c_str(), &fd);

    if (hFind != INVALID_HANDLE_VALUE) {
        do {
            files.push_back(fd.cFileName);
        } while (FindNextFileW(hFind, &fd));
        FindClose(hFind);
    }
#elif OS_MAC
    if (DIR *pdir = opendir(dir.string().c_str())) {
        struct dirent *entry = readdir(pdir);
        while (entry != NULL) {
            if (entry->d_type & (DT_REG | DT_DIR)) {
                files.push_back(entry->d_name);
            }
            entry = readdir(pdir);
        }
        closedir(pdir);
    }
#endif

    return files;
}