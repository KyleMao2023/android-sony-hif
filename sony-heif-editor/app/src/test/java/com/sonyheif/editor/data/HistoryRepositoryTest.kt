package com.sonyheif.editor.data

import com.sonyheif.editor.model.CurvePoint
import com.sonyheif.editor.model.EditParams
import com.sonyheif.editor.model.EditRecord
import com.sonyheif.editor.model.HistoryStep
import com.sonyheif.editor.model.ToneMappingMode
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder

class HistoryRepositoryTest {

    @get:Rule
    val tempFolder = TemporaryFolder()

    @Test
    fun savesLoadsListsAndDeletesMetadataOnly() {
        val repo = HistoryRepository(tempFolder.newFolder("meta"))
        val p1 = EditParams(exposure = 0.75f, highlights = -0.4f, toneMappingMode = ToneMappingMode.AGX)
        val p2 = p1.copy(
            curves = p1.curves.copy(
                master = listOf(CurvePoint(0f, 0f), CurvePoint(0.5f, 0.62f), CurvePoint(1f, 1f)),
            ),
        )
        val record = EditRecord(
            fingerprint = "abc123def456",
            sourceUri = "content://media/external/images/media/42",
            displayName = "DSC00001.HIF",
            formatTag = "10-bit HLG · HIF",
            width = 9504,
            height = 6336,
            isHdr = true,
            updatedAtMs = 1733900000000L,
            activeStepIndex = 1,
            steps = listOf(
                HistoryStep("s0", "原图", 1733900000000L, EditParams()),
                HistoryStep("s1", "调整曝光与曲线", 1733900005000L, p2),
            ),
        )

        repo.saveRecord(record, null)
        assertTrue(repo.totalMetadataBytes() > 0L)
        assertTrue("Metadata JSON must stay tiny (<4KB)", repo.totalMetadataBytes() < 4096L)

        val loaded = repo.loadRecord("abc123def456")
        assertNotNull(loaded)
        assertEquals(record, loaded)
        assertEquals(1, repo.listRecent().size)

        repo.deleteRecord("abc123def456")
        assertNull(repo.loadRecord("abc123def456"))
        assertEquals(0, repo.listRecent().size)
    }
}
