"use strict";

function makePageArchive(entries) {
  // Stored ZIP entries. The editor uses ASCII paths and archives at most 100 pages.
  const encoder = new TextEncoder();
  const localRecords = [];
  const directory = [];
  let localSize = 0;
  let directorySize = 0;

  const crcTable = Uint32Array.from({ length: 256 }, (_, value) => {
    for (let bit = 0; bit < 8; bit += 1) {
      value = (value >>> 1) ^ (value & 1 ? 0xedb88320 : 0);
    }
    return value;
  });

  for (const { name, bytes } of entries) {
    const path = encoder.encode(name);
    let crc = 0xffffffff;
    for (const byte of bytes) crc = (crc >>> 8) ^ crcTable[(crc ^ byte) & 0xff];
    crc ^= 0xffffffff;

    const local = new Uint8Array(30 + path.length);
    const localFields = new DataView(local.buffer);
    localFields.setUint32(0, 0x04034b50, true);
    localFields.setUint16(4, 20, true);
    localFields.setUint16(12, 0x21, true); // DOS date, January 1, 1980.
    localFields.setUint32(14, crc, true);
    localFields.setUint32(18, bytes.length, true);
    localFields.setUint32(22, bytes.length, true);
    localFields.setUint16(26, path.length, true);
    local.set(path, 30);

    const central = new Uint8Array(46 + path.length);
    const centralFields = new DataView(central.buffer);
    centralFields.setUint32(0, 0x02014b50, true);
    centralFields.setUint16(4, 20, true);
    central.set(local.subarray(4, 30), 6);
    centralFields.setUint32(42, localSize, true);
    central.set(path, 46);

    localRecords.push(local, bytes);
    directory.push(central);
    localSize += local.length + bytes.length;
    directorySize += central.length;
  }

  const end = new DataView(new ArrayBuffer(22));
  end.setUint32(0, 0x06054b50, true);
  end.setUint16(8, entries.length, true);
  end.setUint16(10, entries.length, true);
  end.setUint32(12, directorySize, true);
  end.setUint32(16, localSize, true);
  return new Blob([...localRecords, ...directory, end.buffer], { type: "application/zip" });
}
