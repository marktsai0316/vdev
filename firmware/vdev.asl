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

            /* VM Buffer 往返測試，不呼叫 OEM 方法或存取硬體。
               Arg0=實例，Arg1=方法 ID，Arg2=測試 Buffer。 */
            Method (WMBB, 3, Serialized)
            {
                If (LOr (LNotEqual (ObjectType (Arg0), One),
                         LNotEqual (ObjectType (Arg1), One)))
                {
                    Return (Buffer (Zero) {})
                }
                If (LOr (LNotEqual (Arg0, Zero), LNotEqual (Arg1, One)))
                {
                    Return (Buffer (Zero) {})
                }
                If (LNotEqual (ObjectType (Arg2), 0x03))
                {
                    Return (Buffer (Zero) {})
                }
                If (LNotEqual (SizeOf (Arg2), 0x04))
                {
                    Return (Buffer (Zero) {})
                }
                Return (Arg2)
            }
        }
    }
}
