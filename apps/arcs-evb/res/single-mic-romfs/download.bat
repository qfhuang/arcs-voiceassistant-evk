SET DOWNLOAD_SERIAL_PORT=COM49

.\cskburn.exe -s %DOWNLOAD_SERIAL_PORT% -b 3000000 -C arcs  0x0      bins\boot.bin  --verify-all 
.\cskburn.exe -s %DOWNLOAD_SERIAL_PORT% -b 3000000 -C arcs  0x40000  bins\ap.bin  --verify-all 
.\cskburn.exe -s %DOWNLOAD_SERIAL_PORT% -b 3000000 -C arcs  0xC0000  bins\cp.bin  --verify-all
.\cskburn.exe -s %DOWNLOAD_SERIAL_PORT% -b 3000000 -C arcs  0x5C0000 bins\romfs.bin  --verify-all

PAUSE
