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
#define JNI_CLASS_MEMBERS(METHOD, STATICMETHOD, FIELD, STATICFIELD, CALLBACK) \
    STATICMETHOD (getMainLooper, "getMainLooper", "()Landroid/os/Looper;")

DECLARE_JNI_CLASS (AndroidLooper, "android/os/Looper")
#undef JNI_CLASS_MEMBERS

#define JNI_CLASS_MEMBERS(METHOD, STATICMETHOD, FIELD, STATICFIELD, CALLBACK)                                                                                        \
    METHOD (constructor, "<init>", "(Landroid/content/Context;)V")                                                                                                    \
    METHOD (setTitle, "setTitle", "(Ljava/lang/CharSequence;)Landroid/app/AlertDialog$Builder;")                                                                      \
    METHOD (setMessage, "setMessage", "(Ljava/lang/CharSequence;)Landroid/app/AlertDialog$Builder;")                                                                  \
    METHOD (setPositiveButton, "setPositiveButton", "(Ljava/lang/CharSequence;Landroid/content/DialogInterface$OnClickListener;)Landroid/app/AlertDialog$Builder;")   \
    METHOD (setNegativeButton, "setNegativeButton", "(Ljava/lang/CharSequence;Landroid/content/DialogInterface$OnClickListener;)Landroid/app/AlertDialog$Builder;")   \
    METHOD (setNeutralButton, "setNeutralButton", "(Ljava/lang/CharSequence;Landroid/content/DialogInterface$OnClickListener;)Landroid/app/AlertDialog$Builder;")     \
    METHOD (setOnCancelListener, "setOnCancelListener", "(Landroid/content/DialogInterface$OnCancelListener;)Landroid/app/AlertDialog$Builder;")                      \
    METHOD (show, "show", "()Landroid/app/AlertDialog;")

DECLARE_JNI_CLASS (AndroidAlertDialogBuilder, "android/app/AlertDialog$Builder")
#undef JNI_CLASS_MEMBERS

//==============================================================================
/** Shows the dialog from the UI thread of the application, and answers for its buttons.

    It is the Runnable posted to the UI thread and the listener of the dialog, which keeps it alive.
*/
class NativeMessageBoxPresenter final : public AndroidInterfaceImplementer
{
public:
    NativeMessageBoxPresenter (const NativeMessageBox::Options& options, NativeMessageBox::Callback callback)
        : options (options)
        , callback (std::move (callback))
    {
    }

private:
    jobject invoke (jobject proxy, jobject method, jobjectArray args) override
    {
        auto* env = getEnv();
        const auto methodName = yupString ((jstring) env->CallObjectMethod (method, JavaMethod.getName));

        if (methodName == "run")
        {
            showDialog (env, proxy);
            return nullptr;
        }

        if (methodName == "onClick")
        {
            // The buttons are told as -1, -2 and -3: the positive, the negative and the neutral one
            LocalRef<jobject> which (env->GetObjectArrayElement (args, 1));
            const auto index = -1 - static_cast<int> (env->CallIntMethod (which.get(), JavaInteger.intValue));
            const auto buttons = DialogWindow::getStandardButtons (options.buttonSet);

            answer (isPositiveAndBelow (index, static_cast<int> (buttons.size())) ? buttons[static_cast<size_t> (index)].buttonId
                                                                                  : DialogWindow::cancelButtonId);
            return nullptr;
        }

        if (methodName == "onCancel")
        {
            answer (DialogWindow::cancelButtonId);
            return nullptr;
        }

        return AndroidInterfaceImplementer::invoke (proxy, method, args);
    }

    void showDialog (JNIEnv* env, jobject listener)
    {
        LocalRef<jobject> activity (getCurrentActivity());

        if (activity.get() == nullptr)
            activity = getMainActivity();

        if (activity.get() == nullptr)
        {
            answer (DialogWindow::cancelButtonId);
            return;
        }

        LocalRef<jobject> builder (env->NewObject (AndroidAlertDialogBuilder, AndroidAlertDialogBuilder.constructor, activity.get()));

        if (builder.get() != nullptr)
        {
            const auto buttons = DialogWindow::getStandardButtons (options.buttonSet);
            const jmethodID buttonSetters[] = { AndroidAlertDialogBuilder.setPositiveButton,
                                                AndroidAlertDialogBuilder.setNegativeButton,
                                                AndroidAlertDialogBuilder.setNeutralButton };

            env->CallObjectMethod (builder.get(), AndroidAlertDialogBuilder.setTitle, javaString (options.title).get());
            env->CallObjectMethod (builder.get(), AndroidAlertDialogBuilder.setMessage, javaString (options.message).get());
            env->CallObjectMethod (builder.get(), AndroidAlertDialogBuilder.setOnCancelListener, listener);

            for (size_t index = 0; index < buttons.size() && index < std::size (buttonSetters); ++index)
                env->CallObjectMethod (builder.get(), buttonSetters[index], javaString (buttons[index].text).get(), listener);

            env->CallObjectMethod (builder.get(), AndroidAlertDialogBuilder.show);
        }

        // A dialog that could not be made answers as a canceled one, instead of throwing in the UI thread
        if (env->ExceptionCheck())
        {
            env->ExceptionClear();
            answer (DialogWindow::cancelButtonId);
        }
    }

    void answer (int buttonId)
    {
        if (const auto answered = std::exchange (callback, nullptr))
            answered (buttonId);
    }

    NativeMessageBox::Options options;
    NativeMessageBox::Callback callback;
};

//==============================================================================
void NativeMessageBox::showPlatformDialog (Callback callback)
{
    auto* env = getEnv();

    if (env == nullptr)
    {
        callback (DialogWindow::cancelButtonId);
        return;
    }

    // The proxy owns the presenter
    auto presenter = CreateJavaInterface (new NativeMessageBoxPresenter (options, callback),
                                          StringArray { "android/content/DialogInterface$OnClickListener",
                                                        "android/content/DialogInterface$OnCancelListener",
                                                        "java/lang/Runnable" });

    LocalRef<jobject> looper (env->CallStaticObjectMethod (AndroidLooper, AndroidLooper.getMainLooper));
    LocalRef<jobject> handler (env->NewObject (AndroidHandler, AndroidHandler.constructorWithLooper, looper.get()));

    if (presenter.get() == nullptr || ! env->CallBooleanMethod (handler.get(), AndroidHandler.post, presenter.get()))
        callback (DialogWindow::cancelButtonId);
}

} // namespace yup
