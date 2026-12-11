# Class and method names stay as they are, so a stack trace in the logs
# reads without a mapping file. R8 still merges and inlines code and
# moves file names and line numbers into mapping.txt; the exact lines
# come from `make -C mobile/Android retrace`.
-dontobfuscate

# Strip every android.util.Log call from the release APK at compile time.
# Even if a Log call slips in, the shrinker removes it before it can
# reach logcat.
-assumenosideeffects class android.util.Log {
    public static *** v(...);
    public static *** d(...);
    public static *** i(...);
    public static *** w(...);
    public static *** e(...);
    public static *** wtf(...);
}
