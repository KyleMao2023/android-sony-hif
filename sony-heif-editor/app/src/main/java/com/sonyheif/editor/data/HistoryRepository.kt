package com.sonyheif.editor.data

import android.content.Context
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import com.sonyheif.editor.model.EditRecord
import kotlinx.serialization.encodeToString
import kotlinx.serialization.json.Json
import java.io.File
import java.io.FileOutputStream

class HistoryRepository(private val rootDir: File) {

    constructor(context: Context) : this(File(context.filesDir, "editor_meta"))

    private val historyDir = File(rootDir, "history").apply { mkdirs() }
    private val thumbDir = File(rootDir, "thumbs").apply { mkdirs() }

    private val json = Json {
        ignoreUnknownKeys = true
        encodeDefaults = true
        prettyPrint = false
    }

    fun loadRecord(fingerprint: String): EditRecord? {
        val file = recordFile(fingerprint)
        if (!file.exists()) return null
        return runCatching {
            json.decodeFromString<EditRecord>(file.readText(Charsets.UTF_8))
        }.getOrNull()
    }

    fun saveRecord(record: EditRecord, previewThumb: Bitmap? = null) {
        historyDir.mkdirs()
        val target = recordFile(record.fingerprint)
        val tmp = File(historyDir, "${record.fingerprint}.json.tmp")
        tmp.writeText(json.encodeToString(record), Charsets.UTF_8)
        if (target.exists()) target.delete()
        if (!tmp.renameTo(target)) {
            target.writeText(tmp.readText(Charsets.UTF_8), Charsets.UTF_8)
            tmp.delete()
        }

        if (previewThumb != null) {
            thumbDir.mkdirs()
            val thumbTarget = thumbFile(record.fingerprint)
            val thumbTmp = File(thumbDir, "${record.fingerprint}.jpg.tmp")
            FileOutputStream(thumbTmp).use { fos ->
                previewThumb.compress(Bitmap.CompressFormat.JPEG, 85, fos)
            }
            if (thumbTarget.exists()) thumbTarget.delete()
            if (!thumbTmp.renameTo(thumbTarget)) {
                thumbTmp.copyTo(thumbTarget, overwrite = true)
                thumbTmp.delete()
            }
        }
    }

    fun listRecent(): List<EditRecord> {
        val files = historyDir.listFiles { f -> f.isFile && f.name.endsWith(".json") } ?: return emptyList()
        return files.mapNotNull { f ->
            runCatching { json.decodeFromString<EditRecord>(f.readText(Charsets.UTF_8)) }.getOrNull()
        }.sortedByDescending { it.updatedAtMs }
    }

    fun loadThumbBitmap(fingerprint: String): Bitmap? {
        val f = thumbFile(fingerprint)
        if (!f.exists()) return null
        return runCatching { BitmapFactory.decodeFile(f.absolutePath) }.getOrNull()
    }

    fun deleteRecord(fingerprint: String) {
        recordFile(fingerprint).delete()
        thumbFile(fingerprint).delete()
    }

    fun totalMetadataBytes(): Long {
        val h = historyDir.listFiles()?.sumOf { it.length() } ?: 0L
        val t = thumbDir.listFiles()?.sumOf { it.length() } ?: 0L
        return h + t
    }

    private fun recordFile(fingerprint: String): File = File(historyDir, "$fingerprint.json")
    private fun thumbFile(fingerprint: String): File = File(thumbDir, "$fingerprint.jpg")
}
