// The size a picture file states.

/// The pixels of a PNG, a GIF or a JPEG of @p type in base64; null for a file
/// that is none.
export function imageSize(data: string, type: string) {
  if (data.length % 4 !== 0 || !/^[A-Za-z0-9+/]+={0,2}$/.test(data)) {
    return null;
  }
  const bytes = atob(data);
  const at = (index: number) => bytes.charCodeAt(index);
  const big = (index: number) => at(index) * 256 + at(index + 1);
  const little = (index: number) => at(index + 1) * 256 + at(index);
  const sized = (width: number, height: number) =>
    width > 0 && height > 0 ? { width, height } : null;

  if (type === "image/png" && bytes.startsWith("\x89PNG\r\n\x1a\n")) {
    return sized(big(16) * 65536 + big(18), big(20) * 65536 + big(22));
  }
  if (type === "image/gif" && /^GIF8[79]a/.test(bytes.slice(0, 6))) {
    return sized(little(6), little(8));
  }
  if (type === "image/jpeg" && bytes.startsWith("\xff\xd8")) {
    for (let index = 2; at(index) === 0xff; index += 2 + big(index + 2)) {
      const marker = at(index + 1);
      // a frame header, not a table of the same range
      if (
        marker >= 0xc0 &&
        marker <= 0xcf &&
        ![0xc4, 0xc8, 0xcc].includes(marker)
      ) {
        return sized(big(index + 7), big(index + 5));
      }
    }
  }
  return null;
}
