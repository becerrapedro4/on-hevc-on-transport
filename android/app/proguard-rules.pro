# Puente JNI: libon_app.so resuelve los métodos por nombre de símbolo
# (Java_com_on_mobile_on_OnNative_*), así que la clase y sus métodos nativos
# no pueden renombrarse ni eliminarse.
-keep class com.on.mobile.on.OnNative { *; }
-keepclassmembers class * {
    native <methods>;
}
