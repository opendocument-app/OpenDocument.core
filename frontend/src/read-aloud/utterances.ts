// What is read at a time: a block of text, or a part of a long one.

interface ReadPiece {
  /// Null for the space between two lines.
  node: Node | null;
  begin: number;
  end: number;
}

// UTF-16 units: under what any engine takes at once (Android's is 4000),
// and short enough that `previous` does not go back far. A longer block
// goes in parts, cut at the end of a sentence.
export const LIMIT = 1000;

const END = "[.!?…。！？][\"'”’»)\\]]*";
const SENTENCE_END = new RegExp(`${END}\\s*$`);

/// The text of a box, or of lines read as one.
export class ReadBlock {
  /// The boxes it flows in, more than one where lines were joined.
  readonly owners: Element[];
  text = "";
  readonly pieces: ReadPiece[] = [];

  constructor(owner: Element) {
    this.owners = [owner];
  }

  get first(): Node {
    return this.pieces[0].node!;
  }

  get last(): Node {
    return this.pieces[this.pieces.length - 1].node!;
  }

  get lastOwner(): Element {
    return this.owners[this.owners.length - 1];
  }

  /// Whether the voice can stop after it.
  get complete(): boolean {
    return SENTENCE_END.test(this.text) || this.text.length >= LIMIT;
  }

  blankFrom(offset: number): boolean {
    return this.text.slice(offset).trim() === "";
  }

  add(node: Node | null, text: string) {
    const begin = this.text.length;
    this.text += text;
    this.pieces.push({ node, begin, end: this.text.length });
  }

  /// Reads on with the line after it.
  join(line: ReadBlock) {
    if (!/[-\s]$/.test(this.text)) {
      this.add(null, " ");
    }
    line.pieces.forEach((piece) => {
      this.add(piece.node, line.text.slice(piece.begin, piece.end));
    });
    this.owners.push(line.owners[0]);
  }
}

/// `Intl.Segmenter`, which Chrome has from 87 on.
type SentenceSegmenter = new (
  locale: undefined,
  options: { granularity: "sentence" },
) => { segment(text: string): Iterable<{ index: number }> };

/// Where the last sentence of @p text starts.
function lastSentence(text: string): number {
  const Segmenter = (Intl as { Segmenter?: SentenceSegmenter }).Segmenter;
  let start = 0;
  if (Segmenter !== undefined) {
    const sentences = new Segmenter(undefined, { granularity: "sentence" });
    for (const each of sentences.segment(text)) {
      start = each.index;
    }
    return start;
  }
  const sentence = new RegExp(`${END}\\s+(?=\\S)`, "g");
  while (sentence.exec(text) !== null) {
    start = sentence.lastIndex;
  }
  return start;
}

/// How much of @p text goes at once: all of it where it fits, else up to the
/// end of the last sentence that does, else of the last word.
function speakable(text: string): number {
  if (text.length <= LIMIT) {
    return text.length;
  }
  const start = text.slice(0, LIMIT);
  const pair = /[\ud800-\udbff]$/.test(start);
  return (
    lastSentence(start) ||
    start.lastIndexOf(" ") + 1 ||
    (pair ? LIMIT - 1 : LIMIT)
  );
}

let counter = 0;

/// The part of a block from @p from that the voice takes at once.
export class Utterance {
  readonly id = `r${++counter}`;
  readonly block: ReadBlock;
  readonly from: number;
  readonly to: number;
  readonly text: string;
  /// Where the voice is, null while the host has not said.
  word: [begin: number, end: number] | null = null;
  /// Whether the text was edited since.
  stale = false;

  constructor(block: ReadBlock, from = 0) {
    this.block = block;
    this.from = from;
    this.to = from + speakable(block.text.slice(from));
    this.text = block.text.slice(from, this.to);
  }

  get lang(): string | null {
    const marked = this.block.owners[0].closest<HTMLElement>("[lang]");
    return (marked ?? document.documentElement).lang || null;
  }
}
