const zipCrcTable = Uint32Array.from({ length: 256 }, (_, value) => {
  for (let bit = 0; bit < 8; bit += 1) value = (value >>> 1) ^ (value & 1 ? 0xedb88320 : 0);
  return value;
});

function zipCrc(bytes: Uint8Array) {
  let crc = 0xffffffff;
  for (const byte of bytes) crc = (crc >>> 8) ^ zipCrcTable[(crc ^ byte) & 0xff];
  return (crc ^ 0xffffffff) >>> 0;
}

export interface ZipInput {
  name: string;
  bytes: Uint8Array<ArrayBuffer>;
}

export interface ZipEntry {
  name: string;
  size: number;
  read(): Promise<Uint8Array<ArrayBuffer>>;
}

export function makeZipArchive(entries: ZipInput[]) {
  // Stored ZIP entries. Paths beyond ASCII set the UTF-8 flag.
  const encoder = new TextEncoder();
  const localRecords: Uint8Array<ArrayBuffer>[] = [];
  const directory: Uint8Array<ArrayBuffer>[] = [];
  let localSize = 0;
  let directorySize = 0;

  for (const { name, bytes } of entries) {
    const path = encoder.encode(name);

    const local = new Uint8Array(30 + path.length);
    const localFields = new DataView(local.buffer);
    localFields.setUint32(0, 0x04034b50, true);
    localFields.setUint16(4, 20, true);
    if (path.some((byte) => byte > 0x7f)) localFields.setUint16(6, 0x0800, true);
    localFields.setUint16(12, 0x21, true); // DOS date, January 1, 1980.
    localFields.setUint32(14, zipCrc(bytes), true);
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

export function readZipDirectory(buffer: ArrayBuffer): ZipEntry[] {
  const data = new DataView(buffer);
  const u16 = (offset: number) => data.getUint16(offset, true);
  const u32 = (offset: number) => data.getUint32(offset, true);
  const decoder = new TextDecoder();
  let end = data.byteLength - 22;
  const earliest = Math.max(0, end - 65535);
  while (end >= earliest && (u32(end) !== 0x06054b50 || end + 22 + u16(end + 20) !== data.byteLength)) end -= 1;
  if (end < earliest || u32(end + 4) || u16(end + 8) !== u16(end + 10)) {
    throw new Error("Choose a standard, single-file ZIP archive.");
  }
  const directory = u32(end + 16);
  const count = u16(end + 10);
  let cursor = directory;
  const entries: ZipEntry[] = [];
  if (directory + u32(end + 12) !== end || count === 65535) throw new Error("Invalid ZIP directory.");
  for (let index = 0; index < count; index += 1) {
    if (cursor + 46 > end || u32(cursor) !== 0x02014b50) throw new Error("Invalid ZIP entry.");
    const nameSize = u16(cursor + 28);
    const next = cursor + 46 + nameSize + u16(cursor + 30) + u16(cursor + 32);
    if (next > end || u16(cursor + 34)) throw new Error("Invalid ZIP entry.");
    const nameBytes = new Uint8Array(buffer, cursor + 46, nameSize);
    const name = decoder.decode(nameBytes);
    const flags = u16(cursor + 8);
    const method = u16(cursor + 10);
    const crc = u32(cursor + 16);
    const packedSize = u32(cursor + 20);
    const size = u32(cursor + 24);
    const local = u32(cursor + 42);
    entries.push({ name, size, async read() {
      if (flags & ~0x080e || (method !== 0 && method !== 8)) {
        throw new Error("Use a ZIP with stored or Deflate entries and no password.");
      }
      if (method === 0 && packedSize !== size) throw new Error("ZIP entry size does not match its header.");
      if (local + 30 + nameSize > directory || u32(local) !== 0x04034b50 ||
          u16(local + 6) !== flags || u16(local + 8) !== method || u16(local + 26) !== nameSize) {
        throw new Error("Invalid ZIP file header.");
      }
      const localName = new Uint8Array(buffer, local + 30, nameSize);
      const start = local + 30 + nameSize + u16(local + 28);
      if (start + packedSize > directory || !nameBytes.every((byte, i) => byte === localName[i])) {
        throw new Error("Invalid ZIP file data.");
      }
      const packed = new Uint8Array(buffer, start, packedSize);
      const bytes = method === 0 ? packed.slice() : await inflateZipEntry(packed, size);
      if (bytes.length !== size || zipCrc(bytes) !== crc) throw new Error("ZIP checksum failed for " + name + ".");
      return bytes;
    } });
    cursor = next;
  }
  if (cursor !== end) throw new Error("Invalid ZIP directory size.");
  return entries;
}

async function inflateZipEntry(packed: Uint8Array<ArrayBuffer>, size: number) {
  let decompressor;
  try {
    decompressor = new DecompressionStream("deflate-raw");
  } catch {
    throw new Error("Unzip this backup first, then open its setup folder.");
  }
  const reader = new Blob([packed]).stream().pipeThrough(decompressor).getReader();
  const bytes = new Uint8Array(size);
  let offset = 0;
  for (;;) {
    const { done, value } = await reader.read();
    if (done) break;
    if (offset + value.length > size) {
      await reader.cancel();
      throw new Error("ZIP entry exceeds its declared size.");
    }
    bytes.set(value, offset);
    offset += value.length;
  }
  if (offset !== size) throw new Error("ZIP entry size does not match its header.");
  return bytes;
}
