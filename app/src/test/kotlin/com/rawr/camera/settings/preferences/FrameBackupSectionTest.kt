package com.rawr.camera.settings.preferences

import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertTrue

class FrameBackupSectionTest {
    @Test fun frameSettingsBelongToTheirDisplayAndImageSections() {
        BackupSection.frameInterfaceKeys.forEach {
            assertEquals(BackupSection.Interface, BackupSection.sectionOf(it))
        }
        assertEquals(BackupSection.Image, BackupSection.sectionOf("jpeg_composition_crop"))
        assertEquals(BackupSection.Interface, BackupSection.sectionOf("capture_mem_slots"))
        assertTrue(SettingsBackupStore.isDeviceLocal("last_composition_selections"))
    }
}
