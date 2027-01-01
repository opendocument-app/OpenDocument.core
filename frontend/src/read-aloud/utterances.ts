// What is read at a time: a block of text, or a part of a long one.

interface ReadPiece {
  /// Null for the space between two lines.
  node: Node | null;
  begin: number;
  end: number;
}

export interface ReadBlock {
  /// The boxes it flows in, more than one where lines were joined.
  owners: (Element | null)[];
  text: string;
  pieces: ReadPiece[];
  first: Node;
  last: Node;
}

/// A piece within an utterance; `offset` is where in its node it starts.
export interface UtterancePiece extends ReadPiece {
  offset: number;
}

export interface Utterance {
  id: string;
  text: string;
  pieces: UtterancePiece[];
  block: ReadBlock;
  from: number;
  to: number;
  /// Where the voice is, null while the host has not said.
  word: [begin: number, end: number] | null;
  /// Whether the text was edited since.
  stale: boolean;
}

// UTF-16 units: under what any engine takes at once (Android's is 4000),
// and short enough that `previous` does not go back far. A longer block
// goes in parts, cut at the end of a sentence.
export const LIMIT = 1000;

export const SENTENCE_END = /[.!?…。！？]["'”’»)\]]*\s*$/;

/// `Intl.Segmenter`, which Chrome has from 87 on.
type SentenceSegmenter = new (
  locale: undefined,
  options: { granularity: "sentence" },
) => { segment(text: string): Iterable<{ index: number }> };

/// Where a part of @p text from @p from ends: all of it where it fits,
/// else the end of the last sentence that does, else of the last word.
function utteranceEnd(text: string, from: number) {
  if (text.length - from <= LIMIT) {
    return text.length;
  }
  const window_ = text.slice(from, from + LIMIT);
  let cut = 0;
  const Segmenter =
    typeof Intl === "undefined"
      ? undefined
      : (Intl as { Segmenter?: SentenceSegmenter }).Segmenter;
  if (Segmenter !== undefined) {
    const segments = new Segmenter(undefined, {
      granularity: "sentence",
    }).segment(window_);
    for (const each of segments) {
      if (each.index > 0) {
        cut = each.index;
      }
    }
  } else {
    const sentence = /[.!?…。！？]["'”’»)\]]*\s+/g;
    for (
      let match = sentence.exec(window_);
      match !== null;
      match = sentence.exec(window_)
    ) {
      if (match.index + match[0].length < window_.length) {
        cut = match.index + match[0].length;
      }
    }
  }
  if (cut === 0) {
    cut = window_.lastIndexOf(" ") + 1;
  }
  if (cut === 0) {
    cut = LIMIT;
    const unit = text.charCodeAt(from + cut - 1);
    if (unit >= 0xd800 && unit <= 0xdbff) {
      --cut;
    }
  }
  return from + cut;
}

let counter = 0;

/// An utterance: the part of @p block from @p from, each piece of its
/// text with the node it came from and where in that node it starts.
export function utteranceFrom(block: ReadBlock, from: number): Utterance {
  const to = utteranceEnd(block.text, from);
  const pieces: UtterancePiece[] = [];
  block.pieces.forEach((piece) => {
    if (piece.end <= from || piece.begin >= to) {
      return;
    }
    pieces.push({
      node: piece.node,
      begin: Math.max(piece.begin, from) - from,
      end: Math.min(piece.end, to) - from,
      offset: Math.max(from - piece.begin, 0),
    });
  });
  return {
    id: `r${++counter}`,
    text: block.text.slice(from, to),
    pieces,
    block,
    from,
    to,
    word: null,
    stale: false,
  };
}
