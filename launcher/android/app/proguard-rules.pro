# SDL3 Java bridge is called heavily from libSDL3.so via JNI.
-keep class org.libsdl.app.** { *; }

# Keep GameActivity overrides called by SDLActivity / JNI.
-keep class org.openmware.app.GameActivity { *; }
