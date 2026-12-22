/*
  ==============================================================================

   This file is part of the YUP library.
   Copyright (c) 2026 - kunitoki@gmail.com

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
*/

namespace yup
{

//==============================================================================
struct AudioPeakProfileCache::State
{
    CriticalSection lock;
    std::map<String, std::weak_ptr<Request>> requests;
    std::map<String, std::shared_ptr<AudioPeakProfile>> profiles;
    ListenerList<Listener> listeners;
    ThreadPool* threadPool = nullptr;
    bool diskCacheEnabled = false;
    File cacheDirectory;

    File getCacheFilePath (const String& cacheKey) const;
    std::shared_ptr<AudioPeakProfile> loadFromDisk (const String& cacheKey);
    void saveToDisk (const String& cacheKey, const AudioPeakProfile& profile);
    bool prepareCacheDirectory() const;
};

struct AudioPeakProfileCache::Request : std::enable_shared_from_this<Request>
{
    Request (std::shared_ptr<State> state, String key)
        : state (std::move (state))
        , key (std::move (key))
    {
    }

    ~Request()
    {
        // A builder can throw, or the pool can discard a job before it runs.
        const ScopedLock guard (state->lock);
        const auto it = state->requests.find (key);
        if (it != state->requests.end() && it->second.expired())
            state->requests.erase (it);
    }

    bool isCurrent() const
    {
        const ScopedLock guard (state->lock);
        const auto it = state->requests.find (key);
        return it != state->requests.end() && it->second.lock().get() == this;
    }

    void notify (std::function<void (Listener&)> callback, bool terminal)
    {
        auto deliver = [self = shared_from_this(), callback = std::move (callback), terminal]
        {
            const ScopedLock guard (self->state->lock);
            if (! self->isCurrent())
                return;

            if (terminal)
                self->state->requests.erase (self->key);

            self->state->listeners.call (callback);
        };

        if (auto* mm = MessageManager::getInstanceWithoutCreating(); mm != nullptr && ! mm->isThisTheMessageThread())
            MessageManager::callAsync (std::move (deliver));
        else
            deliver();
    }

    void finish (std::shared_ptr<AudioPeakProfile> profile, bool store)
    {
        const ScopedLock guard (state->lock);
        if (! isCurrent())
            return;

        completed = true;
        if (profile && profile->isValid())
        {
            if (store)
            {
                state->saveToDisk (key, *profile);
                state->profiles[key] = profile;
            }

            notify ([key = key, profile] (Listener& l) { l.profileReady (key, profile); }, true);
        }
        else
        {
            notify ([key = key] (Listener& l) { l.profileFailed (key); }, true);
        }
    }

    std::shared_ptr<State> state;
    String key;
    bool completed = false;
};

//==============================================================================
AudioPeakProfileCache::AudioPeakProfileCache()
    : state (std::make_shared<State>())
{
    state->cacheDirectory = File::getSpecialLocation (File::tempDirectory)
                                .getChildFile (File::createLegalFileName ("YUP_PeakCache_" + SystemStats::getLogonName()));
}

AudioPeakProfileCache::~AudioPeakProfileCache()
{
    const ScopedLock guard (state->lock);
    state->requests.clear();
    state->listeners.clear();
    state->profiles.clear();
}

//==============================================================================
void AudioPeakProfileCache::setDiskCacheEnabled (bool enabled) noexcept
{
    const ScopedLock guard (state->lock);
    state->diskCacheEnabled = enabled;

    if (enabled)
        state->prepareCacheDirectory();
}

bool AudioPeakProfileCache::isDiskCacheEnabled() const noexcept
{
    const ScopedLock guard (state->lock);
    return state->diskCacheEnabled;
}

void AudioPeakProfileCache::setCacheDirectory (const File& directory)
{
    const ScopedLock guard (state->lock);
    state->cacheDirectory = directory;

    if (state->diskCacheEnabled)
        state->prepareCacheDirectory();
}

File AudioPeakProfileCache::getCacheDirectory() const noexcept
{
    const ScopedLock guard (state->lock);
    return state->cacheDirectory;
}

void AudioPeakProfileCache::setThreadPool (ThreadPool* pool) noexcept
{
    const ScopedLock guard (state->lock);
    state->threadPool = pool;
}

//==============================================================================
std::shared_ptr<AudioPeakProfile> AudioPeakProfileCache::getProfile (const String& cacheKey)
{
    const ScopedLock guard (state->lock);
    const auto it = state->profiles.find (cacheKey);
    return it != state->profiles.end() ? it->second : nullptr;
}

void AudioPeakProfileCache::requestProfile (const String& cacheKey,
                                            std::function<std::shared_ptr<AudioPeakProfile>()> buildFunction,
                                            bool useBackground)
{
    request (cacheKey, [build = std::move (buildFunction)] (const auto&) { return build(); }, useBackground, true);
}

void AudioPeakProfileCache::request (const String& key, Builder build, bool background, bool cacheResult)
{
    auto job = std::make_shared<Request> (state, key);
    ThreadPool* pool = nullptr;
    {
        const ScopedLock guard (state->lock);
        auto& pending = state->requests[key];
        const auto current = pending.lock();
        if (current && ! current->completed)
            return;

        pending = job;
        if (cacheResult)
        {
            auto profile = getProfile (key);
            if (! profile && state->diskCacheEnabled)
            {
                profile = state->loadFromDisk (key);
                if (profile)
                    state->profiles[key] = profile;
            }

            if (profile)
            {
                job->finish (profile, false);
                return;
            }
        }

        if (background)
            pool = state->threadPool;
    }

    auto run = [job, build = std::move (build), cacheResult, pooled = pool != nullptr]
    {
        if (! job->isCurrent())
            return;

        auto* worker = pooled ? ThreadPoolJob::getCurrentThreadPoolJob() : nullptr;
        const auto progress = [job, worker] (double value)
        {
            if ((worker != nullptr && worker->shouldExit()) || ! job->isCurrent())
                return false;

            job->notify ([key = job->key, value] (Listener& l) { l.profileProgress (key, value); }, false);
            return true;
        };

        std::shared_ptr<AudioPeakProfile> profile;
        try
        {
            profile = build (progress);
        }
        catch (const std::exception&)
        {
            job->finish (nullptr, false);
            if (! pooled)
                throw;
            return;
        }

        if (worker == nullptr || ! worker->shouldExit())
            job->finish (std::move (profile), cacheResult);
    };

    if (pool != nullptr)
        pool->addJob (std::move (run));
    else
        run();
}

void AudioPeakProfileCache::cancelPendingRequests (const String& cacheKey)
{
    const ScopedLock guard (state->lock);
    state->requests.erase (cacheKey);
}

void AudioPeakProfileCache::clearMemoryCache()
{
    const ScopedLock guard (state->lock);
    state->profiles.clear();
}

//==============================================================================
void AudioPeakProfileCache::addListener (Listener* listener)
{
    const ScopedLock guard (state->lock);
    state->listeners.add (listener);
}

void AudioPeakProfileCache::removeListener (Listener* listener)
{
    const ScopedLock guard (state->lock);
    state->listeners.remove (listener);
}

//==============================================================================
String AudioPeakProfileCache::generateCacheKey (const File& audioFile)
{
    if (! audioFile.existsAsFile())
        return {};

    const int64 hash = audioFile.hashCode64();
    const int64 modTime = audioFile.getLastModificationTime().toMilliseconds();

    return String::toHexString (hash) + "_" + String::toHexString (modTime);
}

String AudioPeakProfileCache::generateCacheKey (const AudioBuffer<float>& buffer, double sampleRate)
{
    uint64 hash = std::bit_cast<uint64> (sampleRate);
    const auto mix = [&hash] (uint32 word)
    {
        hash = (hash ^ word) * 1099511628211ULL;
    };
    mix (static_cast<uint32> (buffer.getNumSamples()));
    mix (static_cast<uint32> (buffer.getNumChannels()));

    for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
    {
        const float* data = buffer.getReadPointer (channel);
        const int numSamples = buffer.getNumSamples();

        for (int i = 0; i < numSamples; ++i)
            mix (std::bit_cast<uint32> (data[i]));
    }

    return "buffer_" + String::toHexString (hash);
}

int64 AudioPeakProfileCache::getDiskCacheSize() const
{
    const ScopedLock guard (state->lock);
    if (! state->diskCacheEnabled || ! state->cacheDirectory.exists())
        return 0;

    int64 totalSize = 0;
    for (const auto& entry : RangedDirectoryIterator (state->cacheDirectory, false, "*.yuppeaks"))
        totalSize += entry.getFile().getSize();

    return totalSize;
}

void AudioPeakProfileCache::clearDiskCache()
{
    const ScopedLock guard (state->lock);
    if (! state->cacheDirectory.exists())
        return;

    for (const auto& entry : RangedDirectoryIterator (state->cacheDirectory, false, "*.yuppeaks"))
    {
        entry.getFile().deleteFile();
    }
}

//==============================================================================
File AudioPeakProfileCache::State::getCacheFilePath (const String& cacheKey) const
{
    return cacheDirectory.getChildFile (cacheKey + ".yuppeaks");
}

std::shared_ptr<AudioPeakProfile> AudioPeakProfileCache::State::loadFromDisk (const String& cacheKey)
{
    if (! prepareCacheDirectory())
        return nullptr;

    const File cacheFile = getCacheFilePath (cacheKey);

    if (! cacheFile.existsAsFile())
        return nullptr;

    auto profile = std::make_shared<AudioPeakProfile>();
    const auto result = profile->loadFromFile (cacheFile);

    if (result.wasOk() && profile->isValid())
        return profile;

    return nullptr;
}

void AudioPeakProfileCache::State::saveToDisk (const String& cacheKey, const AudioPeakProfile& profile)
{
    if (! diskCacheEnabled || ! prepareCacheDirectory())
        return;

    const File cacheFile = getCacheFilePath (cacheKey);
    profile.saveToFile (cacheFile);
}

bool AudioPeakProfileCache::State::prepareCacheDirectory() const
{
    if (cacheDirectory == File())
        return false;

    if (! cacheDirectory.isDirectory())
    {
        if (cacheDirectory.exists() || ! cacheDirectory.createDirectory())
            return false;

#if YUP_MAC || YUP_IOS || YUP_LINUX || YUP_ANDROID || YUP_BSD
        ::chmod (cacheDirectory.getFullPathName().toRawUTF8(), S_IRWXU);
#endif
    }

#if YUP_MAC || YUP_IOS || YUP_LINUX || YUP_ANDROID || YUP_BSD
    struct stat info;
    if (::lstat (cacheDirectory.getFullPathName().toRawUTF8(), &info) != 0
        || ! S_ISDIR (info.st_mode)
        || info.st_uid != ::geteuid()
        || (info.st_mode & S_IWOTH) != 0)
        return false;
#endif

    return true;
}

} // namespace yup
