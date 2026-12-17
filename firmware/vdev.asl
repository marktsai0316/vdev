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
            Method (GTMP, 0, Serialized)
            {
                Return (0x2A)
            }
        }
    }
}
