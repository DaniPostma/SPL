const vscode = require("vscode");

const DF_WIDGETS = [
  { label: "Window", detail: "df.Window(title, width, height)", doc: "Create a GUI window" },
  { label: "Button", detail: "df.Button(label, onClick)", doc: "Create a clickable button widget" },
  { label: "Label", detail: "df.Label(text)", doc: "Create a text label widget" },
  { label: "Input", detail: "df.Input(placeholder, onChange)", doc: "Create a text input field" },
  { label: "Row", detail: "df.Row(children...)", doc: "Horizontal layout container" },
  { label: "Col", detail: "df.Col(children...)", doc: "Vertical layout container" },
  { label: "Canvas", detail: "df.Canvas(width, height)", doc: "Drawing canvas widget" },
  { label: "Slider", detail: "df.Slider(min, max, value)", doc: "Range slider widget" },
  { label: "Checkbox", detail: "df.Checkbox(label, checked)", doc: "Checkbox toggle widget" },
];

const SPL_NAMESPACES = [
  { label: "spl.gui", detail: "SPL GUI module", doc: "Built-in GUI widgets and windowing" },
  { label: "spl.math", detail: "SPL Math module", doc: "Math functions and constants" },
  { label: "spl.fs", detail: "SPL Filesystem module", doc: "File read/write/exists helpers" },
  { label: "spl.str", detail: "SPL String module", doc: "String manipulation helpers" },
  { label: "spl.list", detail: "SPL List module", doc: "List manipulation helpers" },
  { label: "spl.time", detail: "SPL Time module", doc: "Time and sleep utilities" },
  { label: "spl.sys", detail: "SPL System module", doc: "System args, env, and exit" },
];

const STDLIB_ITEMS = [
  "print", "println",
  "math.sin", "math.cos", "math.sqrt", "math.pow", "math.abs", "math.min", "math.max", "math.PI", "math.E",
  "str.len", "str.upper", "str.lower", "str.trim", "str.split", "str.join", "str.contains",
  "list.len", "list.push", "list.pop", "list.map", "list.filter", "list.reverse",
  "fs.exists", "fs.read", "fs.write", "fs.append", "fs.remove",
  "time.now", "time.now_ms", "time.sleep",
  "sys.args", "sys.env", "sys.exit",
];

const KEYWORDS = ["df", "import", "to", "if", "else", "elif", "while", "for", "in", "return", "true", "false", "null"];

function activate(context) {
  const completionProvider = vscode.languages.registerCompletionItemProvider(
    "spl",
    {
      provideCompletionItems(document, position) {
        const linePrefix = document.lineAt(position).text.slice(0, position.character);

        if (linePrefix.endsWith("df.")) {
          return DF_WIDGETS.map((w) => {
            const item = new vscode.CompletionItem(w.label, vscode.CompletionItemKind.Constructor);
            item.detail = w.detail;
            item.documentation = w.doc;
            return item;
          });
        }

        if (linePrefix.endsWith("spl.")) {
          return SPL_NAMESPACES.map((ns) => {
            const shortName = ns.label.replace(/^spl\./, "");
            const item = new vscode.CompletionItem(shortName, vscode.CompletionItemKind.Module);
            item.detail = ns.detail;
            item.documentation = ns.doc;
            return item;
          });
        }

        const items = [];

        const importSnippet = new vscode.CompletionItem("import spl.<lib> to pkg, file", vscode.CompletionItemKind.Snippet);
        importSnippet.insertText = new vscode.SnippetString(
          "import spl.${1:lib} to ${2:pkg}, ${3:file}\n{spl.${1:lib} {\nimport"
        );
        importSnippet.detail = "Import SPL library package";
        items.push(importSnippet);

        for (const kw of KEYWORDS) {
          items.push(new vscode.CompletionItem(kw, vscode.CompletionItemKind.Keyword));
        }

        for (const fn of STDLIB_ITEMS) {
          items.push(new vscode.CompletionItem(fn, vscode.CompletionItemKind.Function));
        }

        return items;
      },
    },
    "."
  );

  const hoverProvider = vscode.languages.registerHoverProvider("spl", {
    provideHover(document, position) {
      const range = document.getWordRangeAtPosition(position, /[A-Za-z_][A-Za-z0-9_.]*/);
      if (!range) return null;
      const word = document.getText(range);

      if (word.startsWith("df.")) {
        const name = word.slice(3);
        const match = DF_WIDGETS.find((w) => w.label === name);
        if (match) {
          return new vscode.Hover(new vscode.MarkdownString(`**${match.detail}**\n\n${match.doc}`));
        }
      }

      const ns = SPL_NAMESPACES.find((n) => n.label === word);
      if (ns) {
        return new vscode.Hover(new vscode.MarkdownString(`**${ns.detail}**\n\n${ns.doc}`));
      }

      return null;
    },
  });

  context.subscriptions.push(completionProvider, hoverProvider);
}

function deactivate() {}

module.exports = { activate, deactivate };
