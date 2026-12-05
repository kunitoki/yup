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

using AppFocusChangeCallback = void (*)();
AppFocusChangeCallback appFocusChangeCallback = nullptr;

using MenuTrackingChangedCallback = void (*)(bool);
MenuTrackingChangedCallback menuTrackingChangedCallback = nullptr;

//==============================================================================
struct AppDelegateClass final : public ObjCClass<NSObject>
{
    AppDelegateClass()
        : ObjCClass("YUPAppDelegate_")
    {
        // clang-format off
        addMethod(@selector(applicationShouldTerminate:), [](id /*self*/, SEL, NSApplication*)
        {
            if (auto* app = YUPApplicationBase::getInstance())
            {
                app->systemRequestedQuit();

                if (! MessageManager::getInstance()->hasStopMessageBeenSent())
                    return NSTerminateCancel;
            }

            return NSTerminateNow;
        });

        addMethod(@selector(applicationWillTerminate:), [](id /*self*/, SEL, NSNotification*)
        {
            YUPApplicationBase::appWillTerminateByForce();
        });

        addMethod(@selector(handleQuitEvent:withReplyEvent:), [](id self, SEL, NSAppleEventDescriptor*, NSAppleEventDescriptor*)
        {
            if (auto* app = YUPApplicationBase::getInstance())
                app->systemRequestedQuit();
        });

        addMethod(@selector(application:openFile:), [](id /*self*/, SEL, NSApplication*, NSString* filename)
        {
            if (auto* app = YUPApplicationBase::getInstance())
            {
                app->anotherInstanceStarted (quotedIfContainsSpaces (filename));
                return YES;
            }

            return NO;
        });

        addMethod(@selector(application:openFiles:), [](id /*self*/, SEL, NSApplication*, NSArray* filenames)
        {
            if (auto* app = YUPApplicationBase::getInstance())
            {
                StringArray files;

                for (NSString* f in filenames)
                    files.add (quotedIfContainsSpaces (f));

                if (files.size() > 0)
                    app->anotherInstanceStarted (files.joinIntoString (" "));
            }
        });

        addMethod(@selector(applicationDidBecomeActive:), [](id /*self*/, SEL, NSNotification*)
        {
            if ([NSApp activationPolicy] == NSApplicationActivationPolicyRegular && [NSApp keyWindow] == nil)
            {
                for (NSWindow* window in [NSApp orderedWindows])
                {
                    if ([window isVisible] && ! [window isMiniaturized] && [window parentWindow] == nil && [window canBecomeKeyWindow])
                    {
                        [window makeKeyAndOrderFront:nil];
                        break;
                    }
                }
            }

            focusChanged();
        });

        addMethod(@selector(applicationDidResignActive:), [](id /*self*/, SEL, NSNotification*)
        {
            focusChanged();
        });

        addMethod(@selector(applicationWillUnhide:), [](id /*self*/, SEL, NSNotification*)
        {
            focusChanged();
        });

        addMethod(@selector(applicationShouldHandleReopen:hasVisibleWindows:), [](id /*self*/, SEL, NSApplication*, BOOL) -> BOOL
        {
            YUP_BEGIN_IGNORE_DEPRECATION_WARNINGS
            [NSApp activateIgnoringOtherApps:YES];
            YUP_END_IGNORE_DEPRECATION_WARNINGS

            if ([NSApp isHidden])
                [NSApp unhide:nil];

            for (NSWindow* window in [NSApp windows])
                if ([window isMiniaturized])
                    [window deminiaturize:nil];

            NSWindow* keyCandidate = nil;

            for (NSWindow* window in [[NSApp orderedWindows] reverseObjectEnumerator])
            {
                if (! [window isVisible] || [window isMiniaturized] || [window parentWindow] != nil)
                    continue;

                [window orderFrontRegardless];

                if ([window canBecomeKeyWindow])
                    keyCandidate = window;
            }

            if (keyCandidate == nil)
            {
                for (NSWindow* window in [NSApp windows])
                {
                    if ([window isVisible] && ! [window isMiniaturized] && [window parentWindow] == nil && [window canBecomeKeyWindow])
                    {
                        keyCandidate = window;
                        break;
                    }
                }
            }

            if (keyCandidate != nil)
                [keyCandidate makeKeyAndOrderFront:nil];

            return YES;
        });

        addMethod(@selector(applicationSupportsSecureRestorableState:), [](id /*self*/, SEL, NSApplication*) -> BOOL
        {
            return YES;
        });

        YUP_BEGIN_IGNORE_WARNINGS_GCC_LIKE("-Wundeclared-selector")
        addMethod(@selector(getUrl:withReplyEvent:), [](id /*self*/, SEL, NSAppleEventDescriptor* event, NSAppleEventDescriptor*)
        {
            if (auto* app = YUPApplicationBase::getInstance())
                app->anotherInstanceStarted (quotedIfContainsSpaces ([[event paramDescriptorForKeyword: keyDirectObject] stringValue]));
        });

        addMethod(@selector(broadcastMessageCallback:), [](id /*self*/, SEL, NSNotification* n)
        {
            NSDictionary* dict = (NSDictionary*) [n userInfo];
            auto messageString = nsStringToYup ((NSString*) [dict valueForKey: nsStringLiteral ("message")]);
            MessageManager::getInstance()->deliverBroadcastMessage (messageString);
        });

        addMethod(@selector(mainMenuTrackingBegan:), [](id /*self*/, SEL, NSNotification*)
        {
            NullCheckedInvocation::invoke(menuTrackingChangedCallback, true);
        });

        addMethod(@selector(mainMenuTrackingEnded:), [](id /*self*/, SEL, NSNotification*)
        {
            NullCheckedInvocation::invoke(menuTrackingChangedCallback, false);
        });

        // (used as a way of running a dummy thread)
        addMethod(@selector(dummyMethod), [](id /*self*/, SEL) {});
        YUP_END_IGNORE_WARNINGS_GCC_LIKE

#if YUP_PUSH_NOTIFICATIONS
        //==============================================================================
        addIvar<NSObject<NSApplicationDelegate, NSUserNotificationCenterDelegate>*>("pushNotificationsDelegate");

        addMethod(@selector(applicationDidFinishLaunching:), [](id self, SEL, NSNotification* notification)
        {
            if (notification.userInfo != nil)
            {
                YUP_BEGIN_IGNORE_DEPRECATION_WARNINGS
                // NSUserNotification is deprecated from macOS 11, but there doesn't seem to be a
                // replacement for NSApplicationLaunchUserNotificationKey returning a non-deprecated type
                NSUserNotification* userNotification = notification.userInfo[NSApplicationLaunchUserNotificationKey];
                YUP_END_IGNORE_DEPRECATION_WARNINGS

                YUP_BEGIN_IGNORE_WARNINGS_GCC_LIKE ("-Wnullable-to-nonnull-conversion")
                if (userNotification != nil && userNotification.userInfo != nil)
                    [self application: [NSApplication sharedApplication] didReceiveRemoteNotification: userNotification.userInfo];
                YUP_END_IGNORE_WARNINGS_GCC_LIKE
            }
        });

        YUP_BEGIN_IGNORE_WARNINGS_GCC_LIKE("-Wundeclared-selector")
        addMethod(@selector(setPushNotificationsDelegate:), [](id self, SEL, NSObject<NSApplicationDelegate, NSUserNotificationCenterDelegate>* delegate)
        {
            setIvar(self, "pushNotificationsDelegate", delegate);
        });
        YUP_END_IGNORE_WARNINGS_GCC_LIKE

        addMethod(@selector(application:didRegisterForRemoteNotificationsWithDeviceToken:), [](id self, SEL, NSApplication* application, NSData* deviceToken)
        {
            auto* delegate = getPushNotificationsDelegate (self);

            SEL selector = @selector (application:didRegisterForRemoteNotificationsWithDeviceToken:);

            if (delegate != nil && [delegate respondsToSelector: selector])
            {
                NSInvocation* invocation = [NSInvocation invocationWithMethodSignature: [delegate methodSignatureForSelector: selector]];
                [invocation setSelector: selector];
                [invocation setTarget: delegate];
                [invocation setArgument: &application atIndex:2];
                [invocation setArgument: &deviceToken atIndex:3];

                [invocation invoke];
            }
        });

        addMethod(@selector(application:didFailToRegisterForRemoteNotificationsWithError:), [](id self, SEL, NSApplication* application, NSError* error)
        {
            auto* delegate = getPushNotificationsDelegate (self);

            SEL selector =  @selector (application:didFailToRegisterForRemoteNotificationsWithError:);

            if (delegate != nil && [delegate respondsToSelector: selector])
            {
                NSInvocation* invocation = [NSInvocation invocationWithMethodSignature: [delegate methodSignatureForSelector: selector]];
                [invocation setSelector: selector];
                [invocation setTarget: delegate];
                [invocation setArgument: &application atIndex:2];
                [invocation setArgument: &error       atIndex:3];

                [invocation invoke];
            }
        });

        addMethod(@selector(application:didReceiveRemoteNotification:), [](id self, SEL, NSApplication* application, NSDictionary* userInfo)
        {
            auto* delegate = getPushNotificationsDelegate (self);

            SEL selector =  @selector (application:didReceiveRemoteNotification:);

            if (delegate != nil && [delegate respondsToSelector: selector])
            {
                NSInvocation* invocation = [NSInvocation invocationWithMethodSignature: [delegate methodSignatureForSelector: selector]];
                [invocation setSelector: selector];
                [invocation setTarget: delegate];
                [invocation setArgument: &application atIndex:2];
                [invocation setArgument: &userInfo    atIndex:3];

                [invocation invoke];
            }
        });
#endif
        registerClass();

        // clang-format on
    }

   private:
    static void focusChanged()
    {
        if (appFocusChangeCallback != nullptr)
            (*appFocusChangeCallback)();
    }

    static String quotedIfContainsSpaces(NSString* file)
    {
        String s(nsStringToYup(file));
        s = s.unquoted().replace("\"", "\\\"");

        if (s.containsChar(' '))
            s = s.quoted();

        return s;
    }

    //==============================================================================
#if YUP_PUSH_NOTIFICATIONS
    static NSObject<NSApplicationDelegate, NSUserNotificationCenterDelegate>* getPushNotificationsDelegate(id self)
    {
        return getIvar<NSObject<NSApplicationDelegate, NSUserNotificationCenterDelegate>*>(self, "pushNotificationsDelegate");
    }
#endif
};

// This is declared at file scope, so that it's guaranteed to be
// constructed before and destructed after `appDelegate` (below)
static AppDelegateClass appDelegateClass;

//==============================================================================
struct AppDelegate
{
   public:
    AppDelegate()
    {
        delegate = [appDelegateClass.createInstance() init];

        NSNotificationCenter* center = [NSNotificationCenter defaultCenter];

        YUP_BEGIN_IGNORE_WARNINGS_GCC_LIKE("-Wundeclared-selector")
        [center addObserver:delegate
                   selector:@selector(mainMenuTrackingBegan:)
                       name:NSMenuDidBeginTrackingNotification
                     object:nil];
        [center addObserver:delegate
                   selector:@selector(mainMenuTrackingEnded:)
                       name:NSMenuDidEndTrackingNotification
                     object:nil];
        YUP_END_IGNORE_WARNINGS_GCC_LIKE

        if (YUPApplicationBase::isStandaloneApp())
        {
            [NSApp setDelegate:delegate];

            auto* appleEventManager = [NSAppleEventManager sharedAppleEventManager];

            YUP_BEGIN_IGNORE_WARNINGS_GCC_LIKE("-Wundeclared-selector")
            [appleEventManager setEventHandler:delegate
                                   andSelector:@selector(handleQuitEvent:withReplyEvent:)
                                 forEventClass:kCoreEventClass
                                    andEventID:kAEQuitApplication];

            [appleEventManager setEventHandler:delegate
                                   andSelector:@selector(getUrl:withReplyEvent:)
                                 forEventClass:kInternetEventClass
                                    andEventID:kAEGetURL];
            YUP_END_IGNORE_WARNINGS_GCC_LIKE

            YUP_BEGIN_IGNORE_WARNINGS_GCC_LIKE("-Wundeclared-selector")
            [[NSDistributedNotificationCenter defaultCenter] addObserver:delegate
                                                                selector:@selector(broadcastMessageCallback:)
                                                                    name:getBroadcastEventName()
                                                                  object:nil
                                                      suspensionBehavior:NSNotificationSuspensionBehaviorDeliverImmediately];
            YUP_END_IGNORE_WARNINGS_GCC_LIKE

            [NSApp setActivationPolicy:ChildProcessWorker::isWorkerProcess() ? NSApplicationActivationPolicyAccessory
                                                                             : NSApplicationActivationPolicyRegular];
            [NSApp finishLaunching];
        }
        else
        {
            [center addObserver:delegate
                       selector:@selector(applicationDidResignActive:)
                           name:NSApplicationDidResignActiveNotification
                         object:NSApp];

            [center addObserver:delegate
                       selector:@selector(applicationDidBecomeActive:)
                           name:NSApplicationDidBecomeActiveNotification
                         object:NSApp];

            [center addObserver:delegate
                       selector:@selector(applicationWillUnhide:)
                           name:NSApplicationWillUnhideNotification
                         object:NSApp];
        }
    }

    ~AppDelegate()
    {
        [[NSRunLoop currentRunLoop] cancelPerformSelectorsWithTarget:delegate];
        [[NSNotificationCenter defaultCenter] removeObserver:delegate];

        if (YUPApplicationBase::isStandaloneApp())
        {
            [NSApp setDelegate:nil];

            [[NSAppleEventManager sharedAppleEventManager] removeEventHandlerForEventClass:kCoreEventClass andEventID:kAEQuitApplication];
            [[NSAppleEventManager sharedAppleEventManager] removeEventHandlerForEventClass:kInternetEventClass andEventID:kAEGetURL];

            [[NSDistributedNotificationCenter defaultCenter] removeObserver:delegate
                                                                       name:getBroadcastEventName()
                                                                     object:nil];
        }

    }

    static NSString* getBroadcastEventName()
    {
        return yupStringToNS("yup_" + String::toHexString(File::getSpecialLocation(File::currentExecutableFile).hashCode64()));
    }

    InternalMessageQueue messageQueue;
    id delegate;
};

//==============================================================================
void initialiseNSApplication();
void initialiseNSApplication()
{
    YUP_AUTORELEASEPOOL
    {
        [NSApplication sharedApplication];
    }
}

static bool runNSApplication(double millisecondsToRunFor, Atomic<int>& quitMessagePosted)
{
    jassert(millisecondsToRunFor >= 0);

    auto endTime = Time::getMillisecondCounterHiRes() + millisecondsToRunFor;

    while (quitMessagePosted.get() == 0)
    {
        YUP_AUTORELEASEPOOL
        {
            auto msRemaining = endTime - Time::getMillisecondCounterHiRes();
            if (msRemaining <= 0)
                break;

#if YUP_CATCH_UNHANDLED_EXCEPTIONS
            @try
            {
#endif
                CFRunLoopRunInMode(kCFRunLoopDefaultMode, jmin(1.0, msRemaining * 0.001), true);

#if YUP_CATCH_UNHANDLED_EXCEPTIONS
            }
            @catch (NSException* e)
            {
                // An AppKit exception will kill the app, but at least this provides a chance to log it.,
                std::runtime_error ex(std::string("NSException: ") + [[e name] UTF8String] + ", Reason:" + [[e reason] UTF8String]);
                YUPApplicationBase::sendUnhandledException(&ex, __FILE__, __LINE__);
            }
            @finally
            {
            }
#endif
        }
    }

    return quitMessagePosted.get() == 0;
}

static void shutdownNSApp()
{
    [NSApp terminate:nil];
    [NSEvent stopPeriodicEvents];
    [NSEvent startPeriodicEventsAfterDelay:0 withPeriod:0.1];
}

//==============================================================================
void MessageManager::runDispatchLoop()
{
    // must only be called by the message thread!
    jassert(isThisTheMessageThread());

    auto nextCallbackTime = Time::getMillisecondCounterHiRes();

    while (quitMessagePosted.get() == 0)
    {
        YUP_TRY
        {
            nextCallbackTime = getNextEventLoopCallbackTime(nextCallbackTime);

            if (runNSApplication(nextCallbackTime - Time::getMillisecondCounterHiRes(), quitMessagePosted))
            {
                if (loopCallback)
                    loopCallback();
            }
        }
        YUP_CATCH_EXCEPTION
    }
}

void MessageManager::stopDispatchLoop()
{
    if (quitMessagePosted.get())
        return;

    if (isThisTheMessageThread())
    {
        quitMessagePosted = true;

        for (const auto& func : shutdownCallbacks)
            func();

#if YUP_SHUTDOWN_APP_ON_MESSAGEMANAGER_QUIT
        shutdownNSApp();
#endif
    }
    else
    {
        struct QuitCallback final : public CallbackMessage
        {
            QuitCallback() {}
            void messageCallback() override { MessageManager::getInstance()->stopDispatchLoop(); }
        };

        (new QuitCallback())->post();
    }
}

#if YUP_MODAL_LOOPS_PERMITTED
bool MessageManager::runDispatchLoopUntil(int millisecondsToRunFor)
{
    jassert(millisecondsToRunFor >= 0);
    jassert(isThisTheMessageThread()); // must only be called by the message thread

    YUP_TRY
    {
        return runNSApplication(millisecondsToRunFor, quitMessagePosted);
    }
    YUP_CATCH_EXCEPTION

    return quitMessagePosted.get() == 0;
}
#endif

//==============================================================================
static std::unique_ptr<AppDelegate> appDelegate;

void MessageManager::doPlatformSpecificInitialisation()
{
    if (appDelegate == nil)
        appDelegate.reset(new AppDelegate());
}

void MessageManager::doPlatformSpecificShutdown()
{
    appDelegate = nullptr;
}

bool MessageManager::postMessageToSystemQueue(MessageBase* message)
{
    jassert(appDelegate != nil);
    appDelegate->messageQueue.post(message);
    return true;
}

void MessageManager::broadcastMessage(const String& message)
{
    NSDictionary* info = [NSDictionary dictionaryWithObject:yupStringToNS(message)
                                                     forKey:nsStringLiteral("message")];

    [[NSDistributedNotificationCenter defaultCenter] postNotificationName:AppDelegate::getBroadcastEventName()
                                                                   object:nil
                                                                 userInfo:info];
}

//==============================================================================
#if YUP_MAC
struct MountedVolumeListChangeDetector::Pimpl
{
    Pimpl(MountedVolumeListChangeDetector& d)
        : owner(d)
    {
        static ObserverClass cls;
        delegate = [cls.createInstance() init];
        ObserverClass::setOwner(delegate, this);

        NSNotificationCenter* nc = [[NSWorkspace sharedWorkspace] notificationCenter];

        YUP_BEGIN_IGNORE_WARNINGS_GCC_LIKE("-Wundeclared-selector")
        [nc addObserver:delegate selector:@selector(changed:) name:NSWorkspaceDidMountNotification object:nil];
        [nc addObserver:delegate selector:@selector(changed:) name:NSWorkspaceDidUnmountNotification object:nil];
        YUP_END_IGNORE_WARNINGS_GCC_LIKE
    }

    ~Pimpl()
    {
        [[[NSWorkspace sharedWorkspace] notificationCenter] removeObserver:delegate];
    }

   private:
    MountedVolumeListChangeDetector& owner;
    id delegate;

    struct ObserverClass final : public ObjCClass<NSObject>
    {
        ObserverClass()
            : ObjCClass<NSObject>("YUPDriveObserver_")
        {
            addIvar<Pimpl*>("owner");

            YUP_BEGIN_IGNORE_WARNINGS_GCC_LIKE("-Wundeclared-selector")
            addMethod(@selector(changed:), changed);
            YUP_END_IGNORE_WARNINGS_GCC_LIKE

            addProtocol(@protocol(NSTextInput));
            registerClass();
        }

        static Pimpl* getOwner(id self) { return getIvar<Pimpl*>(self, "owner"); }
        static void setOwner(id self, Pimpl* owner) { setIvar(self, "owner", owner); }

        static void changed(id self, SEL, NSNotification*)
        {
            getOwner(self)->owner.mountedVolumeListChanged();
        }
    };
};

MountedVolumeListChangeDetector::MountedVolumeListChangeDetector()
{
    pimpl.reset(new Pimpl(*this));
}

MountedVolumeListChangeDetector::~MountedVolumeListChangeDetector() {}
#endif

} // namespace yup
