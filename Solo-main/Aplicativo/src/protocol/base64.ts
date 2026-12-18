// Base64 <-> texto ASCII/Latin-1, sem depender de atob/btoa (o ble-plx trafega base64).
const ALPHABET = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/';

export function base64FromText(text: string): string {
  let out = '';
  for (let i = 0; i < text.length; i += 3) {
    const a = text.charCodeAt(i) & 0xff;
    const hasB = i + 1 < text.length;
    const hasC = i + 2 < text.length;
    const b = hasB ? text.charCodeAt(i + 1) & 0xff : 0;
    const c = hasC ? text.charCodeAt(i + 2) & 0xff : 0;
    out += ALPHABET[a >> 2];
    out += ALPHABET[((a & 3) << 4) | (b >> 4)];
    out += hasB ? ALPHABET[((b & 15) << 2) | (c >> 6)] : '=';
    out += hasC ? ALPHABET[c & 63] : '=';
  }
  return out;
}

export function textFromBase64(b64: string): string {
  const clean = b64.replace(/[^A-Za-z0-9+/]/g, '');
  let out = '';
  let buffer = 0;
  let bits = 0;
  for (let i = 0; i < clean.length; i++) {
    buffer = (buffer << 6) | ALPHABET.indexOf(clean[i]);
    bits += 6;
    if (bits >= 8) {
      bits -= 8;
      out += String.fromCharCode((buffer >> bits) & 0xff);
      buffer &= (1 << bits) - 1;
    }
  }
  return out;
}
