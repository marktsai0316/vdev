/* 供測試 VM 載入的 SSDT，不包含實體 I/O 資源。 */
DefinitionBlock ("", "SSDT", 2, "VDEV  ", "VDEVTEST", 0x00000001)
{
    Scope (\_SB)
    {
        Device (VDEV)
        {
            /* _HID 對應 INF 的 ACPI 裝置識別碼。 */
            Name (_HID, "GBT1458")
            Name (_UID, One)
            /* 回傳固定測試值 42，不代表實際溫度。 */
#ifdef VDEV_QEMU_PORT80
            /* 只宣告 VM 的 I/O 資源；不定義任何寫入方法。 */
            Name (_CRS, ResourceTemplate ()
            {
                IO (Decode16, 0x0080, 0x0080, 0x01, 0x01)
            })
#endif
            Method (GTMP, 0, Serialized)
            {
                Return (0x2A)
            }

            /* 測試用 stub：保留三個參數，暫不解析或存取硬體。 */
            Method (WMBB, 3, Serialized)
            {
                Return (Zero)
            }
        }
    }
}
