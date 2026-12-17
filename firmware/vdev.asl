DefinitionBlock ("", "SSDT", 2, "VDEV  ", "VDEVTEST", 0x00000001)
{
    Scope (\_SB)
    {
        Device (VDEV)
        {
            Name (_HID, "GBT1458")
            Name (_UID, One)
            Method (GTMP, 0, Serialized)
            {
                Return (0x2A)
            }
        }
    }
}
