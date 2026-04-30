SET DOWNLOAD_SERIAL_PORT=COM49

.\cskburn.exe -s %DOWNLOAD_SERIAL_PORT% -b 3000000 -C arcs  0x0      bins\boot.bin  --verify-all 
.\cskburn.exe -s %DOWNLOAD_SERIAL_PORT% -b 3000000 -C arcs  0x40000  bins\ap.bin  --verify-all 
.\cskburn.exe -s %DOWNLOAD_SERIAL_PORT% -b 3000000 -C arcs  0x100000 bins\romfs.bin  --verify-all 
.\cskburn.exe -s %DOWNLOAD_SERIAL_PORT% -b 3000000 -C arcs  0x800000 bins\cp.bin  --verify-all 

PAUSE
