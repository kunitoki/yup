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

MessageManager::MessageManager() noexcept
    : messageThreadId (Thread::getCurrentThreadId())
{
    YUP_VERSION_ID

    if (YUPApplicationBase::isStandaloneApp())
        Thread::setCurrentThreadName ("YUP Message Thread");

    SignalDispatcher::setAsyncDispatcher ([] (std::function<void()> function)
    {
        return callAsync (std::move (function));
    });
}

MessageManager::~MessageManager() noexcept
{
    SignalDispatcher::setAsyncDispatcher (nullptr);

    broadcaster.reset();

    doPlatformSpecificShutdown();

    jassert (instance == this);
    instance = nullptr; // do this last in case this instance is still needed by doPlatformSpecificShutdown()
}

MessageManager* MessageManager::instance = nullptr;

MessageManager* MessageManager::getInstance()
{
    if (instance == nullptr)
    {
        instance = new MessageManager();
        doPlatformSpecificInitialisation();
    }

    return instance;
}

MessageManager* MessageManager::getInstanceWithoutCreating() noexcept
{
    return instance;
}

void MessageManager::deleteInstance()
{
    deleteAndZero (instance);
}

//==============================================================================
bool MessageManager::MessageBase::post()
{
    auto* mm = MessageManager::instance;

    if (mm == nullptr || mm->quitMessagePosted.get() != 0 || ! postMessageToSystemQueue (this))
    {
        Ptr deleter (this); // (this will delete messages that were just created with a 0 ref count)
        return false;
    }

    return true;
}

//==============================================================================
void MessageManager::registerEventLoopCallback (std::function<void()> loopCallbackToSet)
{
    jassert (isThisTheMessageThread()); // must only be called by the message thread

    loopCallback = std::move (loopCallbackToSet);
}

void MessageManager::setEventLoopInterval (int milliseconds) noexcept
{
    eventLoopInterval = jmax (1, milliseconds);
}

int MessageManager::getEventLoopInterval() const noexcept
{
    return eventLoopInterval.get();
}

double MessageManager::getNextEventLoopCallbackTime (double previousTime) const noexcept
{
    const auto interval = static_cast<double> (eventLoopInterval.get());

    return jmax (previousTime + interval, Time::getMillisecondCounterHiRes() + interval * 0.5);
}

//==============================================================================
void MessageManager::registerShutdownCallback (std::function<void()> shutdownCallbackToAdd)
{
    jassert (isThisTheMessageThread()); // must only be called by the message thread

    shutdownCallbacks.push_back (std::move (shutdownCallbackToAdd));
}

//==============================================================================
#if ! (YUP_APPLE || YUP_WASM)
// implemented in platform-specific code (yup_Messaging_linux.cpp, yup_Messaging_android.cpp and yup_Messaging_windows.cpp)
// Waits for a message up to a number of milliseconds, forever when it is negative, and returns whether one was dispatched
bool yup_dispatchNextMessageOnSystemQueue (int millisecondsToWait);

class MessageManager::QuitMessage final : public MessageManager::MessageBase
{
public:
    QuitMessage() {}

    void messageCallback() override
    {
        if (auto* mm = MessageManager::instance)
            mm->quitMessageReceived = true;
    }

    YUP_DECLARE_NON_COPYABLE (QuitMessage)
};

void MessageManager::runDispatchLoop()
{
    jassert (isThisTheMessageThread()); // must only be called by the message thread

    auto nextCallbackTime = Time::getMillisecondCounterHiRes();

    while (quitMessageReceived.get() == 0)
    {
        YUP_TRY
        {
            int millisecondsToWait = -1;

            if (loopCallback != nullptr)
            {
                if (Time::getMillisecondCounterHiRes() >= nextCallbackTime)
                {
                    loopCallback();

                    if (quitMessageReceived.get() != 0)
                        break;

                    nextCallbackTime = getNextEventLoopCallbackTime (nextCallbackTime);
                }

                millisecondsToWait = jmax (1, static_cast<int> (std::ceil (nextCallbackTime - Time::getMillisecondCounterHiRes())));
            }

            const auto isStopping = quitMessagePosted.get() != 0;

            if (! yup_dispatchNextMessageOnSystemQueue (isStopping ? 0 : millisecondsToWait))
            {
                if (isStopping)
                    quitMessageReceived = true;
                else if (millisecondsToWait < 0)
                    Thread::sleep (1);
            }
        }
        YUP_CATCH_EXCEPTION
    }

    for (const auto& func : shutdownCallbacks)
        func();
}

void MessageManager::stopDispatchLoop()
{
    (new QuitMessage())->post();

    quitMessagePosted = true;
}

#if YUP_MODAL_LOOPS_PERMITTED
bool MessageManager::runDispatchLoopUntil (int millisecondsToRunFor)
{
    jassert (isThisTheMessageThread()); // must only be called by the message thread

    auto endTime = Time::currentTimeMillis() + millisecondsToRunFor;

    while (quitMessageReceived.get() == 0)
    {
        YUP_TRY
        {
            if (loopCallback != nullptr)
                loopCallback();

            if (! yup_dispatchNextMessageOnSystemQueue (millisecondsToRunFor >= 0 ? 0 : -1))
                Thread::sleep (1);
        }
        YUP_CATCH_EXCEPTION

        if (millisecondsToRunFor >= 0 && Time::currentTimeMillis() >= endTime)
            break;
    }

    return quitMessageReceived.get() == 0;
}
#endif

#endif

//==============================================================================
class AsyncFunctionCallback final : public MessageManager::MessageBase
{
public:
    AsyncFunctionCallback (MessageCallbackFunction* const f, void* const param)
        : func (f)
        , parameter (param)
    {
    }

    void messageCallback() override
    {
        result = (*func) (parameter);
        finished.signal();
    }

    WaitableEvent finished;
    std::atomic<void*> result { nullptr };

private:
    MessageCallbackFunction* const func;
    void* const parameter;

    YUP_DECLARE_NON_COPYABLE (AsyncFunctionCallback)
};

void* MessageManager::callFunctionOnMessageThread (MessageCallbackFunction* func, void* parameter)
{
    if (isThisTheMessageThread())
        return func (parameter);

    // If this thread has the message manager locked, then this will deadlock!
    jassert (! currentThreadHasLockedMessageManager());

    const ReferenceCountedObjectPtr<AsyncFunctionCallback> message (new AsyncFunctionCallback (func, parameter));

    if (message->post())
    {
        message->finished.wait();
        return message->result.load();
    }

    jassertfalse; // The OS message queue failed to send the message!
    return nullptr;
}

bool MessageManager::callAsync (std::function<void()> fn)
{
    jassert (fn != nullptr);

    struct AsyncCallInvoker final : public MessageBase
    {
        AsyncCallInvoker (std::function<void()> f)
            : callback (std::move (f))
        {
        }

        void messageCallback() override { callback(); }

        std::function<void()> callback;
    };

    return (new AsyncCallInvoker (std::move (fn)))->post();
}

//==============================================================================
void MessageManager::deliverBroadcastMessage (const String& value)
{
    if (broadcaster != nullptr)
        broadcaster->sendActionMessage (value);
}

void MessageManager::registerBroadcastListener (ActionListener* const listener)
{
    if (broadcaster == nullptr)
        broadcaster.reset (new ActionBroadcaster());

    broadcaster->addActionListener (listener);
}

void MessageManager::deregisterBroadcastListener (ActionListener* const listener)
{
    if (broadcaster != nullptr)
        broadcaster->removeActionListener (listener);
}

//==============================================================================
bool MessageManager::isThisTheMessageThread() const noexcept
{
    return Thread::getCurrentThreadId() == messageThreadId.get();
}

void MessageManager::setCurrentThreadAsMessageThread()
{
    auto thisThread = Thread::getCurrentThreadId();

    messageThreadId.exchange (thisThread);

    if (messageThreadId.get() != thisThread)
    {
#if YUP_WINDOWS
        // This is needed on windows to make sure the message window is created by this thread
        doPlatformSpecificShutdown();
        doPlatformSpecificInitialisation();
#endif
    }
}

bool MessageManager::currentThreadHasLockedMessageManager() const noexcept
{
    auto thisThread = Thread::getCurrentThreadId();
    return thisThread == messageThreadId.get() || thisThread == threadWithLock.get();
}

bool MessageManager::existsAndIsLockedByCurrentThread() noexcept
{
    if (auto i = getInstanceWithoutCreating())
        return i->currentThreadHasLockedMessageManager();

    return false;
}

bool MessageManager::existsAndIsCurrentThread() noexcept
{
    if (auto i = getInstanceWithoutCreating())
        return i->isThisTheMessageThread();

    return false;
}

//==============================================================================
//==============================================================================
/*  The only safe way to lock the message thread while another thread does
    some work is by posting a special message, whose purpose is to tie up the event
    loop until the other thread has finished its business.

    Any other approach can get horribly deadlocked if the OS uses its own hidden locks which
    get locked before making an event callback, because if the same OS lock gets indirectly
    accessed from another thread inside a MM lock, you're screwed. (this is exactly what happens
    in Cocoa).
*/
struct MessageManager::Lock::BlockingMessage final : public MessageManager::MessageBase
{
    explicit BlockingMessage (const MessageManager::Lock* parent) noexcept
        : owner (parent)
    {
    }

    void messageCallback() override
    {
        std::unique_lock lock { mutex };

        if (owner != nullptr)
            owner->setAcquired (true);

        condvar.wait (lock, [&]
        {
            return owner == nullptr;
        });
    }

    void stopWaiting()
    {
        const ScopeGuard scope { [&]
        {
            condvar.notify_one();
        } };
        const std::scoped_lock lock { mutex };
        owner = nullptr;
    }

private:
    std::mutex mutex;
    std::condition_variable condvar;

    const MessageManager::Lock* owner = nullptr;

    YUP_DECLARE_NON_COPYABLE (BlockingMessage)
};

//==============================================================================
MessageManager::Lock::Lock() {}

MessageManager::Lock::~Lock() { exit(); }

void MessageManager::Lock::enter() const noexcept { exclusiveTryAcquire (true); }

bool MessageManager::Lock::tryEnter() const noexcept { return exclusiveTryAcquire (false); }

bool MessageManager::Lock::exclusiveTryAcquire (bool lockIsMandatory) const noexcept
{
    if (lockIsMandatory)
        entryMutex.enter();
    else if (! entryMutex.tryEnter())
        return false;

    const auto result = tryAcquire (lockIsMandatory);

    if (! result)
        entryMutex.exit();

    return result;
}

bool MessageManager::Lock::tryAcquire (bool lockIsMandatory) const noexcept
{
    auto* mm = MessageManager::instance;

    if (mm == nullptr)
    {
        jassertfalse;
        return false;
    }

    if (! lockIsMandatory && [&]
    {
        const std::scoped_lock lock { mutex };
        return std::exchange (abortWait, false);
    }())
    {
        return false;
    }

    if (mm->currentThreadHasLockedMessageManager())
        return true;

    try
    {
        blockingMessage = *new BlockingMessage (this);
    }
    catch (...)
    {
        jassert (! lockIsMandatory);
        return false;
    }

    if (! blockingMessage->post())
    {
        // post of message failed while trying to get the lock
        jassert (! lockIsMandatory);
        blockingMessage = nullptr;
        return false;
    }

    for (;;)
    {
        const auto wasAcquired = [&]
        {
            std::unique_lock lock { mutex };
            condvar.wait (lock, [&]
            {
                return std::exchange (abortWait, false);
            });
            return acquired;
        }();

        if (wasAcquired)
        {
            mm->threadWithLock = Thread::getCurrentThreadId();
            return true;
        }

        if (! lockIsMandatory)
            break;
    }

    // we didn't get the lock

    blockingMessage->stopWaiting();
    blockingMessage = nullptr;
    return false;
}

void MessageManager::Lock::exit() const noexcept
{
    const auto wasAcquired = [&]
    {
        const std::scoped_lock lock { mutex };
        return acquired;
    }();

    if (! wasAcquired)
        return;

    const ScopeGuard unlocker { [&]
    {
        entryMutex.exit();
    } };

    if (blockingMessage == nullptr)
        return;

    if (auto* mm = MessageManager::instance)
    {
        jassert (mm->currentThreadHasLockedMessageManager());
        mm->threadWithLock = {};
    }

    blockingMessage->stopWaiting();
    blockingMessage = nullptr;

    const std::scoped_lock lock { mutex };
    acquired = false;
}

void MessageManager::Lock::abort() const noexcept
{
    setAcquired (false);
}

void MessageManager::Lock::setAcquired (bool x) const noexcept
{
    const ScopeGuard scope { [&]
    {
        condvar.notify_one();
    } };
    const std::scoped_lock lock { mutex };
    abortWait = true;
    acquired = x;
}

//==============================================================================
MessageManagerLock::MessageManagerLock (Thread* threadToCheck)
    : locked (attemptLock (threadToCheck, nullptr))
{
}

MessageManagerLock::MessageManagerLock (ThreadPoolJob* jobToCheck)
    : locked (attemptLock (nullptr, jobToCheck))
{
}

bool MessageManagerLock::attemptLock (Thread* threadToCheck, ThreadPoolJob* jobToCheck)
{
    jassert (threadToCheck == nullptr || jobToCheck == nullptr);

    if (threadToCheck != nullptr)
        threadToCheck->addListener (this);

    if (jobToCheck != nullptr)
        jobToCheck->addListener (this);

    // tryEnter may have a spurious abort (return false) so keep checking the condition
    while ((threadToCheck == nullptr || ! threadToCheck->threadShouldExit())
           && (jobToCheck == nullptr || ! jobToCheck->shouldExit()))
    {
        if (mmLock.tryEnter())
            break;
    }

    if (threadToCheck != nullptr)
    {
        threadToCheck->removeListener (this);

        if (threadToCheck->threadShouldExit())
            return false;
    }

    if (jobToCheck != nullptr)
    {
        jobToCheck->removeListener (this);

        if (jobToCheck->shouldExit())
            return false;
    }

    return true;
}

MessageManagerLock::~MessageManagerLock() { mmLock.exit(); }

void MessageManagerLock::exitSignalSent()
{
    mmLock.abort();
}

//==============================================================================
YUP_API void YUP_CALLTYPE initialiseYup_GUI()
{
    YUP_AUTORELEASEPOOL
    {
        MessageManager::getInstance();
    }
}

YUP_API void YUP_CALLTYPE shutdownYup_GUI()
{
    YUP_AUTORELEASEPOOL
    {
        DeletedAtShutdown::deleteAll();
        MessageManager::deleteInstance();
    }
}

//==============================================================================
std::atomic_int ScopedYupInitialiser_GUI::numScopedInitInstances = 0;

ScopedYupInitialiser_GUI::ScopedYupInitialiser_GUI()
{
    if (numScopedInitInstances.fetch_add (1) == 0)
        initialiseYup_GUI();
}

ScopedYupInitialiser_GUI::~ScopedYupInitialiser_GUI()
{
    if (numScopedInitInstances.fetch_add (-1) == 1)
        shutdownYup_GUI();
}

} // namespace yup
