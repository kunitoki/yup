/*
  ==============================================================================

   This file is part of the YUP library.
   Copyright (c) 2024 - kunitoki@gmail.com

   YUP is an open source library subject to open-source licensing.

   The code included in this file is provided under the terms of the ISC license
   http://www.isc.org/downloads/software-support-policy/isc-license. Permission
   to use, copy, modify, and/or distribute this software for any purpose with or
   without fee is hereby granted provided that the above copyright notice and
   this permission notice appear in all copies.

   YUP IS PROVIDED "AS IS" WITHOUT ANY WARRANTY, AND ALL WARRANTIES, WHETHER
   EXPRESSED OR IMPLIED, INCLUDING MERCHANTABILITY AND FITNESS FOR PURPOSE, ARE
   DISCLAIMED.

  ==============================================================================

   This file is part of the JUCE library.
   Copyright (c) 2022 - Raw Material Software Limited

   JUCE is an open source library subject to commercial or open-source
   licensing.

   The code included in this file is provided under the terms of the ISC license
   http://www.isc.org/downloads/software-support-policy/isc-license. Permission
   To use, copy, modify, and/or distribute this software for any purpose with or
   without fee is hereby granted provided that the above copyright notice and
   this permission notice appear in all copies.

   JUCE IS PROVIDED "AS IS" WITHOUT ANY WARRANTY, AND ALL WARRANTIES, WHETHER
   EXPRESSED OR IMPLIED, INCLUDING MERCHANTABILITY AND FITNESS FOR PURPOSE, ARE
   DISCLAIMED.

  ==============================================================================
*/

namespace yup
{

CriticalSection::CriticalSection() noexcept
{
    pthread_mutexattr_t atts;
    pthread_mutexattr_init (&atts);
    pthread_mutexattr_settype (&atts, PTHREAD_MUTEX_RECURSIVE);
#if ! YUP_ANDROID
    pthread_mutexattr_setprotocol (&atts, PTHREAD_PRIO_INHERIT);
#endif
    pthread_mutex_init (&lock, &atts);
    pthread_mutexattr_destroy (&atts);
}

CriticalSection::~CriticalSection() noexcept { pthread_mutex_destroy (&lock); }

void CriticalSection::enter() const noexcept { pthread_mutex_lock (&lock); }

bool CriticalSection::tryEnter() const noexcept { return pthread_mutex_trylock (&lock) == 0; }

void CriticalSection::exit() const noexcept { pthread_mutex_unlock (&lock); }

//==============================================================================
bool SystemStats::setEnvironmentVariable (const String& name, const String& value)
{
    return ::setenv (name.toUTF8(), value.toUTF8(), 1) == 0;
}

bool SystemStats::removeEnvironmentVariable (const String& name)
{
    return ::unsetenv (name.toUTF8()) == 0;
}

StringPairArray SystemStats::getEnvironmentVariables()
{
    static CriticalSection environmentMutex;

    const CriticalSection::ScopedLockType sl (environmentMutex);

    StringPairArray environmentVariables;

    for (char** env = environ; *env; ++env)
    {
        const String variable (*env);

        environmentVariables.set (
            variable.upToFirstOccurrenceOf ("=", false, false),
            variable.fromFirstOccurrenceOf ("=", false, false));
    }

    return environmentVariables;
}

//==============================================================================
void YUP_CALLTYPE Thread::sleep (int millisecs)
{
    struct timespec time;
    time.tv_sec = millisecs / 1000;
    time.tv_nsec = (millisecs % 1000) * 1000000;

    struct timespec remaining;
    while (nanosleep (&time, &remaining) == -1)
        time = remaining;
}

void YUP_CALLTYPE Process::terminate()
{
#if YUP_ANDROID
    _exit (EXIT_FAILURE);
#else
    std::_Exit (EXIT_FAILURE);
#endif
}

#if YUP_MAC || YUP_LINUX || YUP_BSD
bool Process::setMaxNumberOfFileHandles (int newMaxNumber) noexcept
{
    rlimit lim;

    if (getrlimit (RLIMIT_NOFILE, &lim) == 0)
    {
        if (newMaxNumber <= 0 && lim.rlim_cur == RLIM_INFINITY && lim.rlim_max == RLIM_INFINITY)
            return true;

        if (newMaxNumber > 0 && lim.rlim_cur >= (rlim_t) newMaxNumber)
            return true;
    }

    lim.rlim_cur = lim.rlim_max = newMaxNumber <= 0 ? RLIM_INFINITY : (rlim_t) newMaxNumber;
    return setrlimit (RLIMIT_NOFILE, &lim) == 0;
}

struct MaxNumFileHandlesInitialiser
{
    MaxNumFileHandlesInitialiser() noexcept
    {
#ifndef YUP_PREFERRED_MAX_FILE_HANDLES
        enum
        {
            YUP_PREFERRED_MAX_FILE_HANDLES = 8192
        };
#endif

        // Try to give our app a decent number of file handles by default
        if (! Process::setMaxNumberOfFileHandles (0))
        {
            for (int num = YUP_PREFERRED_MAX_FILE_HANDLES; num > 256; num -= 1024)
                if (Process::setMaxNumberOfFileHandles (num))
                    break;
        }
    }
};

static MaxNumFileHandlesInitialiser maxNumFileHandlesInitialiser;
#endif

//==============================================================================
#if YUP_ALLOW_STATIC_NULL_VARIABLES

YUP_BEGIN_IGNORE_DEPRECATION_WARNINGS

const yup_wchar File::separator = '/';
const StringRef File::separatorString ("/");

YUP_END_IGNORE_DEPRECATION_WARNINGS

#endif

yup_wchar File::getSeparatorChar()
{
    return '/';
}

StringRef File::getSeparatorString() { return "/"; }

//==============================================================================
File File::getCurrentWorkingDirectory()
{
    HeapBlock<char> heapBuffer;

    char localBuffer[1024];
    auto cwd = getcwd (localBuffer, sizeof (localBuffer) - 1);
    size_t bufferSize = 4096;

    while (cwd == nullptr && errno == ERANGE)
    {
        heapBuffer.malloc (bufferSize);
        cwd = getcwd (heapBuffer, bufferSize - 1);
        bufferSize += 1024;
    }

    return File (CharPointer_UTF8 (cwd));
}

bool File::setAsCurrentWorkingDirectory() const
{
    return chdir (getFullPathName().toUTF8()) == 0;
}

//==============================================================================
// The unix siginterrupt function is deprecated - this does the same job.
int yup_siginterrupt ([[maybe_unused]] int sig, [[maybe_unused]] int flag)
{
#if YUP_WASM
    return 0;
#else
#if YUP_ANDROID
    using yup_sigactionflags_type = unsigned long;
#else
    using yup_sigactionflags_type = int;
#endif

    struct ::sigaction act;
    (void) ::sigaction (sig, nullptr, &act);

    if (flag != 0)
        act.sa_flags &= static_cast<yup_sigactionflags_type> (~SA_RESTART);
    else
        act.sa_flags |= static_cast<yup_sigactionflags_type> (SA_RESTART);

    return ::sigaction (sig, &act, nullptr);
#endif
}

//==============================================================================
namespace
{
#if YUP_LINUX || (YUP_IOS && (! TARGET_OS_MACCATALYST) && (! __DARWIN_ONLY_64_BIT_INO_T)) // (this iOS stuff is to avoid a simulator bug)
using yup_statStruct = struct stat64;
#define YUP_STAT stat64
#else
using yup_statStruct = struct stat;
#define YUP_STAT stat
#endif

bool yup_stat (const String& fileName, yup_statStruct& info)
{
    return fileName.isNotEmpty()
        && YUP_STAT (fileName.toUTF8(), &info) == 0;
}

// if this file doesn't exist, find a parent of it that does..
bool yup_doStatFS (File f, struct statfs& result)
{
    for (int i = 5; --i >= 0;)
    {
        if (f.exists())
            break;

        f = f.getParentDirectory();
    }

    return statfs (f.getFullPathName().toUTF8(), &result) == 0;
}

#if YUP_APPLE
static int64 getCreationTime (const yup_statStruct& s) noexcept
{
    return (int64) s.st_birthtime;
}
#else
static int64 getCreationTime (const yup_statStruct& s) noexcept
{
    return (int64) s.st_ctime;
}
#endif

void updateStatInfoForFile (const String& path, bool* isDir, int64* fileSize, Time* modTime, Time* creationTime, bool* isReadOnly)
{
    if (isDir != nullptr || fileSize != nullptr || modTime != nullptr || creationTime != nullptr)
    {
        yup_statStruct info;
        const bool statOk = yup_stat (path, info);

        if (isDir != nullptr)
            *isDir = statOk && ((info.st_mode & S_IFDIR) != 0);
        if (fileSize != nullptr)
            *fileSize = statOk ? (int64) info.st_size : 0;
        if (modTime != nullptr)
            *modTime = Time (statOk ? (int64) info.st_mtime * 1000 : 0);
        if (creationTime != nullptr)
            *creationTime = Time (statOk ? getCreationTime (info) * 1000 : 0);
    }

    if (isReadOnly != nullptr)
        *isReadOnly = access (path.toUTF8(), W_OK) != 0;
}

Result getResultForErrno()
{
    return Result::fail (String (strerror (errno)));
}

Result getResultForReturnValue (int value)
{
    return value == -1 ? getResultForErrno() : Result::ok();
}

int getFD (void* handle) noexcept { return (int) (pointer_sized_int) handle; }

void* fdToVoidPointer (int fd) noexcept { return (void*) (pointer_sized_int) fd; }
} // namespace

bool File::isDirectory() const
{
#if YUP_ANDROID
    if (isAndroidAssetPath (fullPath))
    {
        auto* assetManager = getAndroidAssetManager();
        if (assetManager == nullptr)
            return false;

        auto relativePath = getAndroidAssetRelativePath (fullPath);

        // A single-file open never succeeds for a directory, so try that first as the common
        // case. Folders aren't stored in the APK, so a directory is one with at least one entry.
        if (auto* asset = AAssetManager_open (assetManager, relativePath.toRawUTF8(), AASSET_MODE_UNKNOWN))
        {
            AAsset_close (asset);
            return false;
        }

        return ! getAndroidAssetFolderEntries (relativePath).isEmpty();
    }
#endif

    yup_statStruct info;

    return fullPath.isNotEmpty()
        && (yup_stat (fullPath, info) && ((info.st_mode & S_IFDIR) != 0));
}

bool File::exists() const
{
#if YUP_ANDROID
    if (isAndroidAssetPath (fullPath))
        return existsAsFile() || isDirectory();
#endif

    return fullPath.isNotEmpty()
        && access (fullPath.toUTF8(), F_OK) == 0;
}

bool File::existsAsFile() const
{
#if YUP_ANDROID
    if (isAndroidAssetPath (fullPath))
    {
        auto* assetManager = getAndroidAssetManager();
        if (assetManager == nullptr)
            return false;

        if (auto* asset = AAssetManager_open (assetManager, getAndroidAssetRelativePath (fullPath).toRawUTF8(), AASSET_MODE_UNKNOWN))
        {
            AAsset_close (asset);
            return true;
        }

        return false;
    }
#endif

    return exists() && ! isDirectory();
}

int64 File::getSize() const
{
#if YUP_ANDROID
    if (isAndroidAssetPath (fullPath))
    {
        auto* assetManager = getAndroidAssetManager();
        if (assetManager == nullptr)
            return 0;

        if (auto* asset = AAssetManager_open (assetManager, getAndroidAssetRelativePath (fullPath).toRawUTF8(), AASSET_MODE_UNKNOWN))
        {
            auto length = (int64) AAsset_getLength64 (asset);
            AAsset_close (asset);
            return length;
        }

        return 0;
    }
#endif

    yup_statStruct info;
    return yup_stat (fullPath, info) ? info.st_size : 0;
}

uint64 File::getFileIdentifier() const
{
    yup_statStruct info;
    return yup_stat (fullPath, info) ? (uint64) info.st_ino : 0;
}

static bool hasEffectiveRootFilePermissions()
{
#if YUP_LINUX || YUP_BSD
    return geteuid() == 0;
#else
    return false;
#endif
}

//==============================================================================
bool File::hasWriteAccess() const
{
    if (exists())
        return (hasEffectiveRootFilePermissions()
                || access (fullPath.toUTF8(), W_OK) == 0);

    if ((! isDirectory()) && fullPath.containsChar (getSeparatorChar()))
        return getParentDirectory().hasWriteAccess();

    return false;
}

bool File::hasReadAccess() const
{
    return fullPath.isNotEmpty()
        && access (fullPath.toUTF8(), R_OK) == 0;
}

static bool yup_createOwnerOnlyFile (const File& file)
{
    const auto fd = open (file.getFullPathName().toUTF8(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);

    if (fd < 0)
        return false;

    close (fd);
    return true;
}

static bool yup_removeDirectoryContents (int dirFd)
{
    auto* dir = fdopendir (dirFd);

    if (dir == nullptr)
    {
        close (dirFd);
        return false;
    }

    std::vector<std::string> names;

    while (auto* entry = readdir (dir))
        if (std::strcmp (entry->d_name, ".") != 0 && std::strcmp (entry->d_name, "..") != 0)
            names.emplace_back (entry->d_name);

    bool worked = true;

    for (const auto& name : names)
    {
        const auto childFd = openat (dirfd (dir), name.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);

        if (childFd >= 0)
        {
            worked = yup_removeDirectoryContents (childFd) && worked;
            worked = unlinkat (dirfd (dir), name.c_str(), AT_REMOVEDIR) == 0 && worked;
        }
        else
        {
            worked = unlinkat (dirfd (dir), name.c_str(), 0) == 0 && worked;
        }
    }

    closedir (dir);
    return worked;
}

static bool yup_deleteRecursivelyWithoutFollowingLinks (const File& file)
{
    const auto fd = open (file.getFullPathName().toUTF8(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);

    if (fd < 0)
        return file.deleteFile();

    const auto worked = yup_removeDirectoryContents (fd);
    return file.deleteFile() && worked;
}

static bool setFileModeFlags (const String& fullPath, mode_t flags, bool shouldSet) noexcept
{
    yup_statStruct info;

    if (! yup_stat (fullPath, info))
        return false;

    info.st_mode &= 0777;

    if (shouldSet)
        info.st_mode |= flags;
    else
        info.st_mode &= ~flags;

    return chmod (fullPath.toUTF8(), (mode_t) info.st_mode) == 0;
}

bool File::setFileReadOnlyInternal (bool shouldBeReadOnly) const
{
    // Write access is only given back to the owner, never to group or others
    return shouldBeReadOnly ? setFileModeFlags (fullPath, S_IWUSR | S_IWGRP | S_IWOTH, false)
                            : setFileModeFlags (fullPath, S_IWUSR, true);
}

bool File::setFileExecutableInternal (bool shouldBeExecutable) const
{
    return setFileModeFlags (fullPath, S_IXUSR | S_IXGRP | S_IXOTH, shouldBeExecutable);
}

void File::getFileTimesInternal (int64& modificationTime, int64& accessTime, int64& creationTime) const
{
    modificationTime = 0;
    accessTime = 0;
    creationTime = 0;

    yup_statStruct info;

    if (yup_stat (fullPath, info))
    {
#if YUP_MAC || (YUP_IOS && __DARWIN_ONLY_64_BIT_INO_T)
        modificationTime = (int64) info.st_mtimespec.tv_sec * 1000 + info.st_mtimespec.tv_nsec / 1000000;
        accessTime = (int64) info.st_atimespec.tv_sec * 1000 + info.st_atimespec.tv_nsec / 1000000;
        creationTime = (int64) info.st_birthtimespec.tv_sec * 1000 + info.st_birthtimespec.tv_nsec / 1000000;
#else
        modificationTime = (int64) info.st_mtime * 1000;
        accessTime = (int64) info.st_atime * 1000;
#if YUP_IOS
        creationTime = (int64) info.st_birthtime * 1000;
#else
        creationTime = (int64) info.st_ctime * 1000;
#endif
#endif
    }
}

bool File::setFileTimesInternal (int64 modificationTime, int64 accessTime, int64 /*creationTime*/) const
{
    yup_statStruct info;

    if ((modificationTime != 0 || accessTime != 0) && yup_stat (fullPath, info))
    {
#if YUP_MAC || (YUP_IOS && __DARWIN_ONLY_64_BIT_INO_T)
        struct timeval times[2];

        bool setModificationTime = (modificationTime != 0);
        bool setAccessTime = (accessTime != 0);

        times[0].tv_sec = setAccessTime ? static_cast<__darwin_time_t> (accessTime / 1000)
                                        : info.st_atimespec.tv_sec;

        times[0].tv_usec = setAccessTime ? static_cast<__darwin_suseconds_t> ((accessTime % 1000) * 1000)
                                         : static_cast<__darwin_suseconds_t> (info.st_atimespec.tv_nsec / 1000);

        times[1].tv_sec = setModificationTime ? static_cast<__darwin_time_t> (modificationTime / 1000)
                                              : info.st_mtimespec.tv_sec;

        times[1].tv_usec = setModificationTime ? static_cast<__darwin_suseconds_t> ((modificationTime % 1000) * 1000)
                                               : static_cast<__darwin_suseconds_t> (info.st_mtimespec.tv_nsec / 1000);

        return utimes (fullPath.toUTF8(), times) == 0;
#else
        struct utimbuf times;
        times.actime = accessTime != 0 ? static_cast<time_t> (accessTime / 1000) : static_cast<time_t> (info.st_atime);
        times.modtime = modificationTime != 0 ? static_cast<time_t> (modificationTime / 1000) : static_cast<time_t> (info.st_mtime);

        return utime (fullPath.toUTF8(), &times) == 0;
#endif
    }

    return false;
}

bool File::deleteFile() const
{
#if YUP_ANDROID
    if (isAndroidAssetPath (fullPath))
        return false; // bundled assets are read-only
#endif

    if (! isSymbolicLink())
    {
        if (! exists())
            return true;

        if (isDirectory())
            return rmdir (fullPath.toUTF8()) == 0;
    }

    return remove (fullPath.toUTF8()) == 0;
}

bool File::moveInternal (const File& dest) const
{
    if (rename (fullPath.toUTF8(), dest.getFullPathName().toUTF8()) == 0)
        return true;

    if (isNonEmptyDirectory())
        return false;

    if (hasWriteAccess() && copyInternal (dest))
    {
        if (deleteFile())
            return true;

        dest.deleteFile();
    }

    return false;
}

bool File::replaceInternal (const File& dest) const
{
    yup_statStruct info;

    if (yup_stat (dest.getFullPathName(), info))
        chmod (fullPath.toUTF8(), info.st_mode & 0777);

    return moveInternal (dest);
}

Result File::createDirectoryInternal (const String& fileName) const
{
#if YUP_ANDROID
    if (isAndroidAssetPath (fileName))
        return Result::fail ("Cannot write to a read-only bundle/asset path: " + fileName);
#endif

    return getResultForReturnValue (mkdir (fileName.toUTF8(), 0777));
}

//==============================================================================
int64 yup_fileSetPosition (void* handle, int64 pos)
{
    if (handle != nullptr && lseek (getFD (handle), (off_t) pos, SEEK_SET) == pos)
        return pos;

    return -1;
}

void FileInputStream::openHandle()
{
#if YUP_ANDROID
    if (isAndroidAssetPath (file.getFullPathName()))
    {
        auto* assetManager = getAndroidAssetManager();
        auto* asset = assetManager != nullptr
                        ? AAssetManager_open (assetManager, getAndroidAssetRelativePath (file.getFullPathName()).toRawUTF8(), AASSET_MODE_RANDOM)
                        : nullptr;

        if (asset != nullptr)
        {
            assetBacked = true;
            cachedAssetLength = (int64) AAsset_getLength64 (asset);
            fileHandle = asset;
        }
        else
        {
            status = Result::fail ("Could not open asset: " + file.getFullPathName());
        }

        return;
    }
#endif

    auto f = open (file.getFullPathName().toUTF8(), O_RDONLY | O_CLOEXEC);
    if (f != -1)
    {
        fileHandle = fdToVoidPointer (f);
    }
    else
    {
        status = getResultForErrno();
    }
}

FileInputStream::~FileInputStream()
{
#if YUP_ANDROID
    if (assetBacked)
    {
        if (fileHandle != nullptr)
            AAsset_close (static_cast<AAsset*> (fileHandle));

        return;
    }
#endif

    if (fileHandle != nullptr)
        close (getFD (fileHandle));
}

size_t FileInputStream::readInternal (void* buffer, size_t numBytes)
{
#if YUP_ANDROID
    if (assetBacked)
    {
        if (fileHandle == nullptr)
            return 0;

        auto result = AAsset_read (static_cast<AAsset*> (fileHandle), buffer, numBytes);

        if (result < 0)
        {
            status = Result::fail ("Error reading asset");
            result = 0;
        }

        return (size_t) result;
    }
#endif

    ssize_t result = 0;

    if (fileHandle != nullptr)
    {
        result = ::read (getFD (fileHandle), buffer, numBytes);

        if (result < 0)
        {
            status = getResultForErrno();
            result = 0;
        }
    }

    return (size_t) result;
}

//==============================================================================
void FileOutputStream::openHandle (OpenMode mode)
{
#if YUP_ANDROID
    if (isAndroidAssetPath (file.getFullPathName()))
    {
        status = Result::fail ("Cannot write to a read-only bundle/asset path: " + file.getFullPathName());
        return;
    }
#endif

    if (mode == OpenMode::append && file.exists())
    {
        auto f = open (file.getFullPathName().toUTF8(), O_RDWR | O_CLOEXEC);

        if (f != -1)
        {
            currentPosition = lseek (f, 0, SEEK_END);

            if (currentPosition >= 0)
            {
                fileHandle = fdToVoidPointer (f);
            }
            else
            {
                status = getResultForErrno();
                close (f);
            }
        }
        else
        {
            status = getResultForErrno();
        }
    }
    else
    {
        auto f = open (file.getFullPathName().toUTF8(), O_RDWR | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 00644);

        if (f != -1)
            fileHandle = fdToVoidPointer (f);
        else
            status = getResultForErrno();
    }
}

void FileOutputStream::closeHandle()
{
    if (fileHandle != nullptr)
    {
        close (getFD (fileHandle));
        fileHandle = nullptr;
    }
}

ssize_t FileOutputStream::writeInternal (const void* data, size_t numBytes)
{
    if (fileHandle == nullptr)
        return 0;

    auto result = ::write (getFD (fileHandle), data, numBytes);

    if (result == -1)
        status = getResultForErrno();

    return (ssize_t) result;
}

#ifndef YUP_ANDROID
void FileOutputStream::flushInternal()
{
    if (fileHandle != nullptr && fsync (getFD (fileHandle)) == -1)
        status = getResultForErrno();
}
#endif

Result FileOutputStream::truncate()
{
    if (fileHandle == nullptr)
        return status;

    flush();
    if (status.failed())
        return status;

    return getResultForReturnValue (ftruncate (getFD (fileHandle), (off_t) currentPosition));
}

//==============================================================================
String SystemStats::getEnvironmentVariable (const String& name, const String& defaultValue)
{
    if (auto s = ::getenv (name.toUTF8()))
        return String::fromUTF8 (s);

    return defaultValue;
}

//==============================================================================
#if ! YUP_WASM
void MemoryMappedFile::openInternal (const File& file, AccessMode mode, bool exclusive)
{
    jassert (mode == readOnly || mode == readWrite);

    if (range.getStart() > 0)
    {
        auto pageSize = sysconf (_SC_PAGE_SIZE);
        range.setStart (range.getStart() - (range.getStart() % pageSize));
    }

    auto filename = file.getFullPathName().toUTF8();

    if (mode == readWrite)
        fileHandle = open (filename, O_CREAT | O_RDWR | O_CLOEXEC, 00644);
    else
        fileHandle = open (filename, O_RDONLY | O_CLOEXEC);

    if (fileHandle != -1)
    {
        range = range.getIntersectionWith (Range<int64> (0, (int64) lseek (fileHandle, 0, SEEK_END)));

        auto m = mmap (nullptr, (size_t) range.getLength(), mode == readWrite ? (PROT_READ | PROT_WRITE) : PROT_READ, exclusive ? MAP_PRIVATE : MAP_SHARED, fileHandle, (off_t) range.getStart());

        if (m != MAP_FAILED)
        {
            address = m;
            madvise (m, (size_t) range.getLength(), MADV_SEQUENTIAL);
        }
        else
        {
            range = Range<int64>();
        }

        close (fileHandle);
        fileHandle = 0;
    }
}

MemoryMappedFile::~MemoryMappedFile()
{
    if (address != nullptr)
        munmap (address, (size_t) range.getLength());

    if (fileHandle != 0)
        close (fileHandle);
}

//==============================================================================
File yup_getExecutableFile();

File yup_getExecutableFile()
{
    struct DLAddrReader
    {
        static String getFilename()
        {
            Dl_info exeInfo;

            auto localSymbol = (void*) yup_getExecutableFile;
            dladdr (localSymbol, &exeInfo);
            return CharPointer_UTF8 (exeInfo.dli_fname);
        }
    };

    static String filename = DLAddrReader::getFilename();
    return File::getCurrentWorkingDirectory().getChildFile (filename);
}
#endif

//==============================================================================
int64 File::getBytesFreeOnVolume() const
{
    struct statfs buf;

    if (yup_doStatFS (*this, buf))
        return (int64) buf.f_bsize * (int64) buf.f_bavail; // Note: this returns space available to non-super user

    return 0;
}

int64 File::getVolumeTotalSize() const
{
    struct statfs buf;

    if (yup_doStatFS (*this, buf))
        return (int64) buf.f_bsize * (int64) buf.f_blocks;

    return 0;
}

String File::getVolumeLabel() const
{
#if YUP_MAC
    struct VolAttrBuf
    {
        u_int32_t length;
        attrreference_t mountPointRef;
        char mountPointSpace[MAXPATHLEN];
    } attrBuf;

    struct attrlist attrList;
    zerostruct (attrList); // (can't use "= {}" on this object because it's a C struct)
    attrList.bitmapcount = ATTR_BIT_MAP_COUNT;
    attrList.volattr = ATTR_VOL_INFO | ATTR_VOL_NAME;

    File f (*this);

    for (;;)
    {
        if (getattrlist (f.getFullPathName().toUTF8(), &attrList, &attrBuf, sizeof (attrBuf), 0) == 0)
            return String::fromUTF8 (((const char*) &attrBuf.mountPointRef) + attrBuf.mountPointRef.attr_dataoffset,
                                     (int) attrBuf.mountPointRef.attr_length);

        auto parent = f.getParentDirectory();

        if (f == parent)
            break;

        f = parent;
    }
#endif

    return {};
}

int File::getVolumeSerialNumber() const
{
    return 0;
}

//==============================================================================
#if ! YUP_IOS
static File getPerUserTempFolder (const String& folderName)
{
    auto folder = File::getSpecialLocation (File::tempDirectory).getChildFile (folderName + "." + String ((int) geteuid()));

    if (mkdir (folder.getFullPathName().toRawUTF8(), 0700) != 0 && errno != EEXIST)
        return File();

    struct stat info;

    if (lstat (folder.getFullPathName().toRawUTF8(), &info) != 0
        || ! S_ISDIR (info.st_mode)
        || info.st_uid != geteuid()
        || (info.st_mode & 077) != 0)
        return File();

    return folder;
}
#endif

//==============================================================================
#if YUP_IOS
class InterProcessLock::Pimpl
{
public:
    Pimpl (const String&, int) {}

    int handle = 1, refCount = 1; // On iOS just fake success..
};

#else

class InterProcessLock::Pimpl
{
public:
    Pimpl (const String& lockName, int timeOutMillisecs)
    {
        auto userFolder = getPerUserTempFolder ("audio.yup.locks");

#if YUP_MAC
        if (! createLockFile (File ("~/Library/Caches/audio.yup.locks").getChildFile (lockName), timeOutMillisecs)
            && userFolder != File())
            // Fallback if the user's home folder is on a network drive with no ability to lock..
            createLockFile (userFolder.getChildFile (lockName), timeOutMillisecs);
#else
        if (userFolder != File())
            createLockFile (userFolder.getChildFile (lockName), timeOutMillisecs);
#endif
    }

    ~Pimpl()
    {
        closeFile();
    }

    bool createLockFile (const File& file, int timeOutMillisecs)
    {
        file.getParentDirectory().createDirectory();
        handle = open (file.getFullPathName().toUTF8(), O_RDWR | O_CREAT | O_NOFOLLOW | O_CLOEXEC, 0600);

        if (handle < 0)
        {
            handle = 0;
            return false;
        }

        struct flock fl;
        zerostruct (fl);

        fl.l_whence = SEEK_SET;
        fl.l_type = F_WRLCK;

        auto endTime = Time::currentTimeMillis() + timeOutMillisecs;

        for (;;)
        {
            auto result = fcntl (handle, F_SETLK, &fl);

            if (result >= 0)
                return true;

            auto error = errno;

            if (error != EINTR)
            {
                if (error == EBADF || error == ENOTSUP)
                {
                    closeFile();
                    return false;
                }

                if (timeOutMillisecs == 0
                    || (timeOutMillisecs > 0 && Time::currentTimeMillis() >= endTime))
                    break;

                Thread::sleep (10);
            }
        }

        closeFile();
        return true; // only false if there's a file system error. Failure to lock still returns true.
    }

    void closeFile()
    {
        if (handle != 0)
        {
            struct flock fl;
            zerostruct (fl);

            fl.l_whence = SEEK_SET;
            fl.l_type = F_UNLCK;

            while (! (fcntl (handle, F_SETLKW, &fl) >= 0 || errno != EINTR))
            {
            }

            close (handle);
            handle = 0;
        }
    }

    int handle = 0, refCount = 1;
};
#endif

InterProcessLock::InterProcessLock (const String& nm)
    : name (nm)
{
}

InterProcessLock::~InterProcessLock()
{
}

bool InterProcessLock::enter (int timeOutMillisecs)
{
    const ScopedLock sl (lock);

    if (pimpl == nullptr)
    {
        pimpl.reset (new Pimpl (name, timeOutMillisecs));

        if (pimpl->handle == 0)
            pimpl.reset();
    }
    else
    {
        pimpl->refCount++;
    }

    return pimpl != nullptr;
}

void InterProcessLock::exit()
{
    const ScopedLock sl (lock);

    // Trying to release the lock too many times!
    jassert (pimpl != nullptr);

    if (pimpl != nullptr && --(pimpl->refCount) == 0)
        pimpl.reset();
}

class PosixThreadAttribute
{
public:
    explicit PosixThreadAttribute (size_t stackSize)
    {
        if (valid && stackSize != 0)
            pthread_attr_setstacksize (&attr, stackSize);
    }

    ~PosixThreadAttribute()
    {
        if (valid)
            pthread_attr_destroy (&attr);
    }

    auto* get() { return valid ? &attr : nullptr; }

private:
    pthread_attr_t attr;
    bool valid { pthread_attr_init (&attr) == 0 };
};

class PosixSchedulerPriority
{
public:
    static PosixSchedulerPriority findCurrentSchedulerAndPriority()
    {
        int scheduler {};
        sched_param param {};
        pthread_getschedparam (pthread_self(), &scheduler, &param);
        return { scheduler, param.sched_priority };
    }

    static PosixSchedulerPriority getNativeSchedulerAndPriority (const std::optional<Thread::RealtimeOptions>& rt,
                                                                 [[maybe_unused]] Thread::Priority prio)
    {
        const auto isRealtime = rt.has_value();

        const auto priority = [&]
        {
            if (isRealtime)
            {
#if ! YUP_WASM
                const auto min = jmax (0, sched_get_priority_min (SCHED_RR));
                const auto max = jmax (1, sched_get_priority_max (SCHED_RR));
#else
                const auto min = 0;
                const auto max = 100;
#endif

                return jmap (rt->getPriority(), 0, 10, min, max);
            }

// We only use this helper if we're on an old macos/ios platform that might
// still respect legacy pthread priorities for SCHED_OTHER.
#if YUP_APPLE
            const auto min = jmax (0, sched_get_priority_min (SCHED_OTHER));
            const auto max = jmax (0, sched_get_priority_max (SCHED_OTHER));

            const auto p = [prio]
            {
                switch (prio)
                {
                    case Thread::Priority::highest:
                        return 4;
                    case Thread::Priority::high:
                        return 3;
                    case Thread::Priority::normal:
                        return 2;
                    case Thread::Priority::low:
                        return 1;
                    case Thread::Priority::background:
                        return 0;
                }

                return 3;
            }();

            if (min != 0 && max != 0)
                return jmap (p, 0, 4, min, max);
#endif

            return 0;
        }();

#if YUP_APPLE || YUP_BSD
        const auto scheduler = SCHED_OTHER;
#elif YUP_LINUX
        const auto backgroundSched = prio == Thread::Priority::background ? SCHED_IDLE
                                                                          : SCHED_OTHER;
        const auto scheduler = isRealtime ? SCHED_RR : backgroundSched;
#else
        const auto scheduler = 0;
#endif

        return { scheduler, priority };
    }

    void apply ([[maybe_unused]] PosixThreadAttribute& attr) const
    {
#if YUP_LINUX || YUP_BSD
        const struct sched_param param {
            getPriority()
        };

        pthread_attr_setinheritsched (attr.get(), PTHREAD_EXPLICIT_SCHED);
        pthread_attr_setschedpolicy (attr.get(), getScheduler());
        pthread_attr_setschedparam (attr.get(), &param);
#endif
    }

    constexpr int getScheduler() const { return scheduler; }

    constexpr int getPriority() const { return priority; }

private:
    constexpr PosixSchedulerPriority (int schedulerIn, int priorityIn)
        : scheduler (schedulerIn)
        , priority (priorityIn)
    {
    }

    int scheduler;
    int priority;
};

static void* makeThreadHandle (PosixThreadAttribute& attr, void* userData, void* (*threadEntryProc) (void*) )
{
    pthread_t handle = {};

    const auto status = pthread_create (&handle, attr.get(), threadEntryProc, userData);

    if (status != 0)
        return nullptr;

    pthread_detach (handle);

    return (void*) handle;
}

void Thread::closeThreadHandle()
{
    threadId = {};
    threadHandle = nullptr;
}

void YUP_CALLTYPE Thread::setCurrentThreadName (const String& name)
{
#if YUP_IOS || YUP_MAC
    YUP_AUTORELEASEPOOL
    {
        [[NSThread currentThread] setName:yupStringToNS (name)];
    }
#elif YUP_LINUX || YUP_BSD || YUP_ANDROID
#if (YUP_BSD                                                        \
     || (YUP_LINUX && (__GLIBC__ * 1000 + __GLIBC_MINOR__) >= 2012) \
     || (YUP_ANDROID && __ANDROID_API__ >= 9))
    if (pthread_setname_np (pthread_self(), name.toRawUTF8()) == ERANGE)
        pthread_setname_np (pthread_self(), name.substring (0, 15).toRawUTF8());
#else
    prctl (PR_SET_NAME, name.toRawUTF8(), 0, 0, 0);
#endif
#endif
}

#if ! YUP_WASM
Thread::ThreadID YUP_CALLTYPE Thread::getCurrentThreadId()
{
    return (ThreadID) pthread_self();
}
#endif

void YUP_CALLTYPE Thread::yield()
{
    sched_yield();
}

//==============================================================================
/* Remove this macro if you're having problems compiling the cpu affinity
   calls (the API for these has changed about quite a bit in various Linux
   versions, and a lot of distros seem to ship with obsolete versions)
*/
#if (! YUP_WASM) && defined(CPU_ISSET) && ! defined(SUPPORT_AFFINITIES)
#define SUPPORT_AFFINITIES 1
#endif

void YUP_CALLTYPE Thread::setCurrentThreadAffinityMask ([[maybe_unused]] uint32 affinityMask)
{
#if SUPPORT_AFFINITIES
    cpu_set_t affinity;
    CPU_ZERO (&affinity);

    for (int i = 0; i < 32; ++i)
    {
        if ((affinityMask & (uint32) (1 << i)) != 0)
        {
            // GCC 12 on FreeBSD complains about CPU_SET irrespective of
            // the type of the first argument
            YUP_BEGIN_IGNORE_WARNINGS_GCC_LIKE ("-Wsign-conversion")
            CPU_SET ((size_t) i, &affinity);
            YUP_END_IGNORE_WARNINGS_GCC_LIKE
        }
    }

#if (! YUP_ANDROID) && ((! (YUP_LINUX || YUP_BSD)) || ((__GLIBC__ * 1000 + __GLIBC_MINOR__) >= 2004))
    pthread_setaffinity_np (pthread_self(), sizeof (cpu_set_t), &affinity);
#elif YUP_ANDROID
    sched_setaffinity (gettid(), sizeof (cpu_set_t), &affinity);
#else
    // NB: this call isn't really correct because it sets the affinity of the process,
    // (getpid) not the thread (not gettid). But it's included here as a fallback for
    // people who are using ridiculously old versions of glibc
    sched_setaffinity (getpid(), sizeof (cpu_set_t), &affinity);
#endif

    sched_yield();

#else
    // affinities aren't supported because either the appropriate header files weren't found,
    // or the SUPPORT_AFFINITIES macro was turned off
    jassertfalse;
#endif
}

//==============================================================================
#if ! YUP_WASM
bool DynamicLibrary::open (const String& name)
{
    close();
    handle = dlopen (name.isEmpty() ? nullptr : name.toUTF8().getAddress(), RTLD_LOCAL | RTLD_NOW);
    return handle != nullptr;
}

void DynamicLibrary::close()
{
    if (handle != nullptr)
    {
        dlclose (handle);
        handle = nullptr;
    }
}

void* DynamicLibrary::getFunction (const String& functionName) noexcept
{
    return handle != nullptr ? dlsym (handle, functionName.toUTF8()) : nullptr;
}

//==============================================================================
#if YUP_LINUX || YUP_ANDROID
static String readPosixConfigFileValue (const char* file, const char* key)
{
    StringArray lines;
    File (file).readLines (lines);

    for (int i = lines.size(); --i >= 0;) // (NB - it's important that this runs in reverse order)
        if (lines[i].upToFirstOccurrenceOf (":", false, false).trim().equalsIgnoreCase (key))
            return lines[i].fromFirstOccurrenceOf (":", false, false).trim();

    return {};
}
#endif

static bool createCloseOnExecPipe (int (&pipeHandles)[2]) noexcept
{
#if YUP_LINUX || YUP_ANDROID
    return pipe2 (pipeHandles, O_CLOEXEC) == 0;
#else
    if (pipe (pipeHandles) != 0)
        return false;

    if (fcntl (pipeHandles[0], F_SETFD, FD_CLOEXEC) == 0 && fcntl (pipeHandles[1], F_SETFD, FD_CLOEXEC) == 0)
        return true;

    close (pipeHandles[0]);
    close (pipeHandles[1]);
    return false;
#endif
}

//==============================================================================
class ChildProcess::ActiveProcess
{
public:
    ActiveProcess (const StringArray& arguments, const Options& options)
    {
        if (! options.environment)
        {
            startProcess (arguments, options, nullptr);
            return;
        }

        const auto& environment = *options.environment;
        StringArray envValues;

        for (const auto& key : environment.getAllKeys())
            envValues.add (key + "=" + environment.getValue (key, {}));

        Array<char*> env;

        for (auto& value : envValues)
            if (value.isNotEmpty())
                env.add (const_cast<char*> (value.toRawUTF8()));

        env.add (nullptr);

        StringArray args = arguments;

        if (args.size() > 0 && ! File::isAbsolutePath (args[0]) && ! args[0].containsChar (File::getSeparatorChar()))
        {
            auto pathVariable = environment.getValue ("PATH", SystemStats::getEnvironmentVariable ("PATH", {}));
            auto pathArray = StringArray::fromTokens (pathVariable, ":", "\"");

            const auto name = args[0];
            args.set (0, String());
            const auto base = options.workingDirectory == File() ? File::getCurrentWorkingDirectory() : options.workingDirectory;

            for (const auto& path : pathArray)
            {
                auto pathFile = base.getChildFile (path).getChildFile (name);
                if (pathFile.existsAsFile())
                {
                    args.set (0, pathFile.getFullPathName());
                    break;
                }
            }
        }

        startProcess (args, options, env.getRawDataPointer());
    }

    ~ActiveProcess()
    {
        if (pipeHandle >= 0)
            close (pipeHandle);

        if (childPID != 0 && ! reaped)
            waitpid (childPID, nullptr, WNOHANG);
    }

    void startProcess (const StringArray& arguments, const Options& options, char* const* environment)
    {
        const auto exe = arguments[0].unquoted();
        const auto* executable = exe.toRawUTF8();
        const auto* directory = options.workingDirectory.getFullPathName().toRawUTF8();
        const auto streamFlags = options.streamFlags;
        Array<char*> args;
        for (const auto& arg : arguments)
            args.add (const_cast<char*> (arg.toRawUTF8()));
        args.add (nullptr);
        auto* argv = args.getRawDataPointer();

        int pipeHandles[2], status[2];
        if (! createCloseOnExecPipe (pipeHandles))
            return;

        if (! createCloseOnExecPipe (status))
        {
            close (pipeHandles[0]);
            close (pipeHandles[1]);
            return;
        }

        const auto result = fork();
        if (result == 0)
        {
            close (status[0]);
            close (pipeHandles[0]);
            const auto fail = [&]
            {
                while (::write (status[1], "!", 1) < 0 && errno == EINTR)
                {
                }
                _exit (-1);
            };

            if (*directory != 0 && chdir (directory) != 0)
                fail();

            if (options.priority == Priority::low)
            {
                errno = 0;
                if (nice (10) == -1 && errno != 0)
                    fail();
            }

            // Keep the source clear of both destinations even if the parent closed a standard descriptor.
            const int output = pipeHandles[1] > STDERR_FILENO ? pipeHandles[1] : fcntl (pipeHandles[1], F_DUPFD_CLOEXEC, STDERR_FILENO + 1);
            const auto redirect = [output, streamFlags] (int flag, int target)
            {
                if ((streamFlags & flag) != 0)
                    return dup2 (output, target) >= 0;

                const int fd = open ("/dev/null", O_WRONLY);
                if (fd < 0 || fd == target)
                    return fd == target;

                const bool ok = dup2 (fd, target) >= 0;
                close (fd);
                return ok;
            };

            if (output < 0 || ! redirect (wantStdOut, STDOUT_FILENO) || ! redirect (wantStdErr, STDERR_FILENO))
                fail();

            close (output);
            if (environment != nullptr)
                execve (executable, argv, environment);
            else
                execvp (executable, argv);

            fail();
        }

        close (pipeHandles[1]);
        close (status[1]);

        // Successful exec closes the status pipe; a byte indicates a setup failure.
        char error;
        ssize_t count;
        do
        {
            count = ::read (status[0], &error, 1);
        } while (count < 0 && errno == EINTR);
        close (status[0]);

        if (result < 0 || count != 0)
        {
            close (pipeHandles[0]);
            if (result > 0)
            {
                if (count < 0)
                    ::kill (result, SIGKILL);
                while (waitpid (result, nullptr, 0) < 0 && errno == EINTR)
                {
                }
            }
            return;
        }

        childPID = result;
        pipeHandle = pipeHandles[0];
    }

    bool isRunning() noexcept
    {
        const ScopedLock sl (statusLock);
        if (childPID == 0 || reaped)
            return false;

        int childState = 0;
        auto pid = waitpid (childPID, &childState, WNOHANG);

        if (pid == 0 || (pid < 0 && errno == EINTR))
            return true;

        reaped = true;

        if (pid < 0)
            exitCode = 1;
        else if (WIFSIGNALED (childState))
            exitCode = 128 + WTERMSIG (childState);
        else
            exitCode = WIFEXITED (childState) ? WEXITSTATUS (childState) : 1;

        return false;
    }

    int read (void* dest, int numBytes, bool block = true) noexcept
    {
        jassert (dest != nullptr && numBytes > 0);

        if (pipeHandle >= 0 && childPID != 0)
        {
            for (;;)
            {
                if (! block)
                {
                    int available = 0;
                    if (ioctl (pipeHandle, FIONREAD, &available) < 0)
                        return -1;
                    if (available == 0)
                        return 0;
                    numBytes = jmin (numBytes, available);
                }

                auto numBytesRead = (int) ::read (pipeHandle, dest, (size_t) numBytes);

                if (numBytesRead >= 0)
                {
                    if (block && numBytesRead == 0)
                        Thread::sleep (1);

                    return numBytesRead;
                }

                // signal occurred during read() so try again
                if (errno == EINTR)
                    continue;

                return block ? 0 : -1;
            }
        }

        return 0;
    }

    bool killProcess() const noexcept
    {
        const ScopedLock sl (statusLock);
        return ! reaped && ::kill (childPID, SIGKILL) == 0;
    }

    uint32 getExitCode() noexcept
    {
        isRunning();
        return exitCode >= 0 ? (uint32) exitCode : 0;
    }

    mutable CriticalSection statusLock;
    int childPID = 0;
    int pipeHandle = -1;
    int exitCode = -1;
    bool reaped = false;

    YUP_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ActiveProcess)
};

bool ChildProcess::start (const String& command, const Options& options)
{
    auto args = StringArray::fromTokens (command, true);
    args.removeEmptyStrings();

    return start (args, options);
}

bool ChildProcess::start (const StringArray& args, const Options& options)
{
    if (args.size() == 0)
        return false;

    activeProcess = std::make_unique<ActiveProcess> (args, options);

    if (activeProcess->childPID == 0)
        activeProcess.reset();

    return activeProcess != nullptr;
}
#endif

} // namespace yup
