# kotlinx.serialization
-keepattributes *Annotation*, InnerClasses
-dontnote kotlinx.serialization.**
-keepclassmembers class kotlinx.serialization.json.** { *** Companion; }
-keepclasseswithmembers class com.narutostorm.cm.** { kotlinx.serialization.KSerializer serializer(...); }
-keep,includedescriptorclasses class com.narutostorm.cm.**$$serializer { *; }
-keepclassmembers class com.narutostorm.cm.** { *** Companion; }
# JNI
-keepclasseswithmembernames class * { native <methods>; }
-keep class com.narutostorm.cm.driver.test.NativeVkTest { *; }
# Runtime game masa depan dimuat via refleksi (RuntimeRegistry): pertahankan kontrak & implementasi.
-keep interface com.narutostorm.cm.runtime.GameRuntime { *; }
-keep class * implements com.narutostorm.cm.runtime.GameRuntime { public <init>(); *; }
-keep class com.narutostorm.cm.runtime.** { *; }
