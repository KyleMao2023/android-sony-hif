-keep class com.sonyheif.editor.nativebridge.** { *; }
-keep interface com.sonyheif.editor.nativebridge.ExportProgressListener { *; }
-keep class * implements com.sonyheif.editor.nativebridge.ExportProgressListener {
    public void onProgress(int, int);
}

-keepattributes *Annotation*, InnerClasses, Signature
-keep,includedescriptorclasses class com.sonyheif.editor.model.** { *; }
-keep,includedescriptorclasses class com.sonyheif.editor.model.**$$serializer { *; }
