// What a URL says after its `#`.

// The 0-based page `#page=N` names, or null for none.
export function hashedIndex(hash: string): number | null {
  const match = /^#(?:.*&)?page=(\d+)(?:&|$)/.exec(hash);
  return match === null ? null : parseInt(match[1], 10) - 1;
}

export function withoutHash(url: string): string {
  return url.split("#")[0];
}
