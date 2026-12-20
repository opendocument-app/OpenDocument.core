// The parts of the API, the same in every language. A name belongs where its
// C++ namesake is declared.

const byFile = {
  'Files': ['odr', 'file', 'filesystem', 'archive', 'text'],
  'HTML': ['html', 'http_server'],
  'Documents': ['document', 'definitions'],
  'Elements': ['document_element', 'sheet_position', 'table_dimension', 'table_position'],
  'Styles': ['style', 'quantity', 'font'],
  'PDF': ['pdf'],
  'Errors and logging': ['exceptions', 'error_code', 'logger'],
};

// what C++ has no type of the same name for
const byName = [
  [/^Html|^Http|^Host|^(View|Rendered|ExternalResource|ReadingPosition|SheetCut|PageCapabilities)$/, 'HTML'],
  [/^Edit|^Inserted|^Content$/, 'Documents'],
  [/^Slide|^ListElement$|^TableAddress$/, 'Elements'],
  [/^Directional|^CellStyle$|^TextBoxPlacement$/, 'Styles'],
  [/Error$|Exception$|^SourceLocation$|^LogSink$/, 'Errors and logging'],
  [/^(Odr|PlainText|TextTranslator|Capabilities|Detection|FileTypeInfo|OpenOptions|EnumTables)$|NativeResource$/, 'Files'],
];

export const groups = Object.keys(byFile);

export function groupOf(file, name) {
  if (name.startsWith('Pdf')) return 'PDF';
  const header = file?.replace(/\.hpp$/, '');
  return (
    groups.find((group) => byFile[group].includes(header)) ??
    byName.find(([pattern]) => pattern.test(name))?.[1]
  );
}
