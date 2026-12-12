The Java code in the native/java subfolders of the modules is not compiled with
the app: it is embedded in the framework as gzipped dex byte-code, in the
native/generated/yup_<ClassName>_bytecode.h headers the native code loads its
classes from (see DECLARE_JNI_CLASS_WITH_BYTECODE).

To re-generate the byte-code of every module after editing or adding a .java
file, run from the root of the repository:

    just java_bytecode

which runs tools/embed_java_bytecode.py. It needs:

- javac in the PATH (a JDK).
- ANDROID_SDK_ROOT or ANDROID_HOME pointing to an Android SDK with a platform
  and the build tools installed. The newest of each is used.

Each .java file is compiled on its own and gives one header, holding the class
and its nested classes: it can use the Android and Java APIs only, not the
other .java files. The byte-code targets the minimal sdk version of YUP apps
(MIN_API in the tool), so guard the use of newer APIs with Build.VERSION.SDK_INT.

Remember that .java files need to be in nested sub-folders which resemble their
package, i.e. a Java class audio.yup.HelloWorld.java should be in the module's
native/java/app/audio/yup folder, and gives the header
native/generated/yup_HelloWorld_bytecode.h holding javaHelloWorldBytecode.
