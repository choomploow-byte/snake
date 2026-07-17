"use strict";

const vscode = require("vscode");
const cp = require("child_process");
const fs = require("fs");
const os = require("os");
const path = require("path");

const selector = { language: "snake", scheme: "file" };

const namespaces = [
  "console",
  "cpu",
  "math",
  "file",
  "time",
  "system",
  "input",
  "audio",
  "render2d",
  "render3d"
];

const keywords = [
  "if",
  "then",
  "else",
  "while",
  "break",
  "continue",
  "fn",
  "return",
  "and",
  "or",
  "not",
  "t",
  "true",
  "false"
];

const types = ["bool", "int", "float", "str", "list", "object", "void"];

const functions = {
  "console.print": sig("console.print(value)", "void", ["value"], "Prints a value followed by a newline.", "print(${1:value})"),
  "console.warn": sig("console.warn(value)", "void", ["value"], "Prints a warning to stderr.", "warn(${1:value})"),
  "console.error": sig("console.error(value)", "void", ["value"], "Prints an error value to stderr.", "error(${1:value})"),
  "console.clear": sig("console.clear()", "void", [], "Clears the console.", "clear()"),
  "console.input": sig("console.input(prompt, lf(type))", "str/int/float/bool", ["prompt", "lf(type)"], "Prompts until input matches the requested type.", "input(${1:\"Prompt\"}, lf(${2:int}))"),

  "file.exists": sig("file.exists(path)", "bool", ["path"], "Returns true when a path exists.", "exists(${1:path})"),
  "file.read": sig("file.read(path)", "str", ["path"], "Reads a text file.", "read(${1:path})"),
  "file.write": sig("file.write(path, content)", "bool", ["path", "content"], "Writes content, replacing the file.", "write(${1:path}, ${2:content})"),
  "file.append": sig("file.append(path, content)", "bool", ["path", "content"], "Appends content to a file.", "append(${1:path}, ${2:content})"),
  "file.delete": sig("file.delete(path)", "bool", ["path"], "Deletes a file.", "delete(${1:path})"),

  "math.abs": sig("math.abs(value)", "number", ["value"], "Absolute value.", "abs(${1:value})"),
  "math.min": sig("math.min(a, b)", "number", ["a", "b"], "Smaller of two numbers.", "min(${1:a}, ${2:b})"),
  "math.max": sig("math.max(a, b)", "number", ["a", "b"], "Larger of two numbers.", "max(${1:a}, ${2:b})"),
  "math.round": sig("math.round(value)", "int", ["value"], "Rounds a number.", "round(${1:value})"),
  "math.floor": sig("math.floor(value)", "int", ["value"], "Rounds down.", "floor(${1:value})"),
  "math.ceil": sig("math.ceil(value)", "int", ["value"], "Rounds up.", "ceil(${1:value})"),
  "math.sqrt": sig("math.sqrt(value)", "float", ["value"], "Square root.", "sqrt(${1:value})"),
  "math.power": sig("math.power(a, b)", "float", ["a", "b"], "Raises a to b.", "power(${1:a}, ${2:b})"),
  "math.sin": sig("math.sin(value)", "float", ["value"], "Sine.", "sin(${1:value})"),
  "math.cos": sig("math.cos(value)", "float", ["value"], "Cosine.", "cos(${1:value})"),
  "math.tan": sig("math.tan(value)", "float", ["value"], "Tangent.", "tan(${1:value})"),

  "cpu.random.number": sig("cpu.random.number(start t end)", "int", ["start t end"], "Inclusive random integer range.", "number(${1:1} t ${2:10})"),
  "cpu.random.float": sig("cpu.random.float(start, end)", "float", ["start", "end"], "Random float in a range.", "float(${1:float(0.0)}, ${2:float(1.0)})"),
  "cpu.random.bool": sig("cpu.random.bool()", "bool", [], "Random true or false.", "bool()"),

  "time.wait": sig("time.wait(seconds)", "void", ["seconds"], "Waits for a number of seconds.", "wait(${1:float(1.0)})"),
  "time.now": sig("time.now()", "float", [], "Current wall-clock time in seconds.", "now()"),
  "time.millis": sig("time.millis()", "int", [], "Monotonic milliseconds.", "millis()"),

  "system.os": sig("system.os()", "str", [], "Returns the current OS name.", "os()"),
  "audio.beep": sig("audio.beep(frequency, seconds)", "void", ["frequency", "seconds"], "Plays a native Windows beep.", "beep(${1:440}, ${2:float(0.25)})"),

  "input.keyDown": sig("input.keyDown(key)", "bool", ["key"], "Returns true while a key is pressed.", "keyDown(${1:\"Left\"})"),
  "input.mouseX": sig("input.mouseX()", "float", [], "Mouse X position.", "mouseX()"),
  "input.mouseY": sig("input.mouseY()", "float", [], "Mouse Y position.", "mouseY()"),
  "input.mouseDown": sig("input.mouseDown(button)", "bool", ["button"], "Mouse button state.", "mouseDown(${1:0})"),

  "render2d.open": sig("render2d.open(width, height, title)", "bool", ["width", "height", "title"], "Opens a native 2D window.", "open(${1:800}, ${2:600}, ${3:\"Snake 2D\"})"),
  "render2d.title": sig("render2d.title(title)", "void", ["title"], "Sets the 2D window title.", "title(${1:\"Snake 2D\"})"),
  "render2d.clear": sig("render2d.clear(r, g, b)", "void", ["r", "g", "b"], "Clears the 2D back buffer.", "clear(${1:18}, ${2:22}, ${3:32})"),
  "render2d.rectangle": sig("render2d.rectangle(x, y, w, h, r, g, b)", "void", ["x", "y", "w", "h", "r", "g", "b"], "Draws a filled rectangle.", "rectangle(${1:x}, ${2:y}, ${3:float(80.0)}, ${4:float(80.0)}, ${5:60}, ${6:220}, ${7:140})"),
  "render2d.circle": sig("render2d.circle(x, y, radius, r, g, b)", "void", ["x", "y", "radius", "r", "g", "b"], "Draws a filled circle.", "circle(${1:x}, ${2:y}, ${3:float(30.0)}, ${4:240}, ${5:190}, ${6:70})"),
  "render2d.line": sig("render2d.line(x1, y1, x2, y2, r, g, b)", "void", ["x1", "y1", "x2", "y2", "r", "g", "b"], "Draws a line.", "line(${1:x1}, ${2:y1}, ${3:x2}, ${4:y2}, ${5:120}, ${6:150}, ${7:255})"),
  "render2d.triangle": sig("render2d.triangle(x1, y1, x2, y2, x3, y3, r, g, b)", "void", ["x1", "y1", "x2", "y2", "x3", "y3", "r", "g", "b"], "Draws a filled triangle.", "triangle(${1:x1}, ${2:y1}, ${3:x2}, ${4:y2}, ${5:x3}, ${6:y3}, ${7:255}, ${8:180}, ${9:80})"),
  "render2d.text": sig("render2d.text(x, y, text, r, g, b)", "void", ["x", "y", "text", "r", "g", "b"], "Draws text.", "text(${1:x}, ${2:y}, ${3:\"Text\"}, ${4:240}, ${5:240}, ${6:245})"),
  "render2d.loadImage": sig("render2d.loadImage(path)", "int", ["path"], "Loads a BMP image and returns an id.", "loadImage(${1:\"image.bmp\"})"),
  "render2d.drawImage": sig("render2d.drawImage(image, x, y)", "void", ["image", "x", "y"], "Draws a loaded image.", "drawImage(${1:image}, ${2:x}, ${3:y})"),
  "render2d.present": sig("render2d.present()", "void", [], "Presents the 2D frame.", "present()"),
  "render2d.isOpen": sig("render2d.isOpen()", "bool", [], "Returns true while the window exists.", "isOpen()"),
  "render2d.closeRequested": sig("render2d.closeRequested()", "bool", [], "Returns true after the user closes the window.", "closeRequested()"),
  "render2d.close": sig("render2d.close()", "void", [], "Closes the 2D window.", "close()"),
  "render2d.keyDown": sig("render2d.keyDown(key)", "bool", ["key"], "Reads keyboard state.", "keyDown(${1:\"Left\"})"),
  "render2d.mouseX": sig("render2d.mouseX()", "float", [], "Mouse X position.", "mouseX()"),
  "render2d.mouseY": sig("render2d.mouseY()", "float", [], "Mouse Y position.", "mouseY()"),
  "render2d.mouseDown": sig("render2d.mouseDown(button)", "bool", ["button"], "Mouse button state.", "mouseDown(${1:0})"),
  "render2d.deltaTime": sig("render2d.deltaTime()", "float", [], "Seconds since previous present.", "deltaTime()"),

  "render3d.open": sig("render3d.open(width, height, title)", "bool", ["width", "height", "title"], "Opens a Direct3D 11 window.", "open(${1:900}, ${2:650}, ${3:\"Snake 3D\"})"),
  "render3d.createScene": sig("render3d.createScene()", "bool", [], "Creates a basic 3D scene.", "createScene()"),
  "render3d.createCamera": sig("render3d.createCamera(fov)", "int", ["fov"], "Creates a perspective camera.", "createCamera(${1:float(70.0)})"),
  "render3d.createCube": sig("render3d.createCube(size)", "int", ["size"], "Creates a cube and returns its id.", "createCube(${1:float(1.6)})"),
  "render3d.setPosition": sig("render3d.setPosition(id, x, y, z)", "void", ["id", "x", "y", "z"], "Sets object position.", "setPosition(${1:id}, ${2:float(0.0)}, ${3:float(0.0)}, ${4:float(0.0)})"),
  "render3d.setRotation": sig("render3d.setRotation(id, x, y, z)", "void", ["id", "x", "y", "z"], "Sets object rotation.", "setRotation(${1:id}, ${2:x}, ${3:y}, ${4:z})"),
  "render3d.setScale": sig("render3d.setScale(id, x, y, z)", "void", ["id", "x", "y", "z"], "Sets object scale.", "setScale(${1:id}, ${2:float(1.0)}, ${3:float(1.0)}, ${4:float(1.0)})"),
  "render3d.setMaterialColor": sig("render3d.setMaterialColor(id, r, g, b)", "void", ["id", "r", "g", "b"], "Sets cube material color.", "setMaterialColor(${1:id}, ${2:70}, ${3:210}, ${4:245})"),
  "render3d.setDirectionalLight": sig("render3d.setDirectionalLight(x, y, z)", "void", ["x", "y", "z"], "Sets directional light.", "setDirectionalLight(${1:float(-0.4)}, ${2:float(-1.0)}, ${3:float(0.6)})"),
  "render3d.render": sig("render3d.render()", "void", [], "Renders one 3D frame.", "render()"),
  "render3d.isOpen": sig("render3d.isOpen()", "bool", [], "Returns true while the 3D window exists.", "isOpen()"),
  "render3d.closeRequested": sig("render3d.closeRequested()", "bool", [], "Returns true after the user closes the 3D window.", "closeRequested()"),
  "render3d.close": sig("render3d.close()", "void", [], "Closes the 3D window.", "close()"),
  "render3d.keyDown": sig("render3d.keyDown(key)", "bool", ["key"], "Reads keyboard state.", "keyDown(${1:\"Left\"})"),
  "render3d.mouseX": sig("render3d.mouseX()", "float", [], "Mouse X position.", "mouseX()"),
  "render3d.mouseY": sig("render3d.mouseY()", "float", [], "Mouse Y position.", "mouseY()"),
  "render3d.deltaTime": sig("render3d.deltaTime()", "float", [], "Seconds since previous render.", "deltaTime()")
};

const namespaceMembers = buildNamespaceMembers();

let output;
let diagnostics;
let checkTimers = new Map();

function activate(context) {
  output = vscode.window.createOutputChannel("Snake");
  diagnostics = vscode.languages.createDiagnosticCollection("snake");
  context.subscriptions.push(output, diagnostics);

  context.subscriptions.push(vscode.commands.registerCommand("snake.runFile", runCurrentFile));
  context.subscriptions.push(vscode.commands.registerCommand("snake.checkFile", () => checkCurrentFile(true)));
  context.subscriptions.push(vscode.commands.registerCommand("snake.restartDiagnostics", restartDiagnostics));

  context.subscriptions.push(vscode.languages.registerCompletionItemProvider(selector, completionProvider(), ".", "("));
  context.subscriptions.push(vscode.languages.registerHoverProvider(selector, hoverProvider()));
  context.subscriptions.push(vscode.languages.registerSignatureHelpProvider(selector, signatureProvider(), "(", ","));
  context.subscriptions.push(vscode.languages.registerDocumentFormattingEditProvider(selector, formatterProvider()));
  context.subscriptions.push(vscode.languages.registerDocumentSymbolProvider(selector, symbolProvider()));
  context.subscriptions.push(vscode.languages.registerDefinitionProvider(selector, definitionProvider()));
  context.subscriptions.push(vscode.languages.registerCodeLensProvider(selector, codeLensProvider()));

  context.subscriptions.push(vscode.workspace.onDidOpenTextDocument(scheduleDiagnostics));
  context.subscriptions.push(vscode.workspace.onDidSaveTextDocument(scheduleDiagnostics));
  context.subscriptions.push(vscode.workspace.onDidChangeTextDocument(event => {
    if (event.document.languageId !== "snake") return;
    if (vscode.workspace.getConfiguration("snake").get("diagnostics.runOnChange")) {
      scheduleDiagnostics(event.document);
    }
  }));

  for (const document of vscode.workspace.textDocuments) {
    scheduleDiagnostics(document);
  }
}

function deactivate() {
  if (diagnostics) diagnostics.dispose();
  if (output) output.dispose();
}

function sig(label, returns, params, documentation, insertText) {
  return { label, returns, params, documentation, insertText };
}

function buildNamespaceMembers() {
  const map = new Map();
  for (const ns of namespaces) map.set(ns, []);
  map.set("cpu.random", []);
  for (const fullName of Object.keys(functions)) {
    const parts = fullName.split(".");
    for (let i = 1; i < parts.length; i++) {
      const base = parts.slice(0, i).join(".");
      const member = parts[i];
      if (!map.has(base)) map.set(base, []);
      if (!map.get(base).includes(member)) map.get(base).push(member);
    }
  }
  map.set("math", [...new Set([...(map.get("math") || []), "pi"])]);
  return map;
}

function completionProvider() {
  return {
    provideCompletionItems(document, position) {
      const linePrefix = document.lineAt(position).text.slice(0, position.character);
      const memberMatch = linePrefix.match(/([A-Za-z_][A-Za-z0-9_]*(?:\.[A-Za-z_][A-Za-z0-9_]*)*)\.([A-Za-z_]*)$/);
      if (memberMatch) {
        return completionsForMember(memberMatch[1]);
      }

      const items = [];
      for (const keyword of keywords) items.push(item(keyword, vscode.CompletionItemKind.Keyword, "Snake keyword"));
      for (const typeName of types) {
        const completion = item(typeName, vscode.CompletionItemKind.TypeParameter, "Snake type");
        if (["bool", "int", "float", "str", "list", "object"].includes(typeName)) {
          completion.insertText = new vscode.SnippetString(`${typeName}(\${1})`);
        }
        items.push(completion);
      }
      for (const ns of namespaces) items.push(item(ns, vscode.CompletionItemKind.Module, "Snake built-in namespace"));
      items.push(functionCompletion("combine", "combine(value)", "Convert joined values into one str.", "combine(${1:\"Hello \"} ++ ${2:name})"));
      items.push(functionCompletion("lf", "lf(type)", "Looking-for marker for typed input.", "lf(${1:int})"));

      for (const variable of findVariables(document)) items.push(item(variable.name, vscode.CompletionItemKind.Variable, variable.detail));
      for (const fn of findFunctions(document)) items.push(functionCompletion(fn.name, fn.signature, "User-defined Snake function.", `${fn.name}(${fn.snippetArgs})`));
      return items;
    }
  };
}

function completionsForMember(base) {
  const members = namespaceMembers.get(base) || [];
  return members.map(memberName => {
    const full = `${base}.${memberName}`;
    if (namespaceMembers.has(full)) return item(memberName, vscode.CompletionItemKind.Module, `${full} namespace`);
    if (full === "math.pi") return item(memberName, vscode.CompletionItemKind.Constant, "math.pi: float");
    const meta = functions[full];
    if (meta) return functionCompletion(memberName, meta.label, meta.documentation, meta.insertText);
    return item(memberName, vscode.CompletionItemKind.Property, full);
  });
}

function item(label, kind, detail) {
  const completion = new vscode.CompletionItem(label, kind);
  completion.detail = detail;
  return completion;
}

function functionCompletion(label, detail, documentation, snippet) {
  const completion = new vscode.CompletionItem(label, vscode.CompletionItemKind.Function);
  completion.detail = detail;
  completion.documentation = documentation;
  completion.insertText = new vscode.SnippetString(snippet);
  return completion;
}

function hoverProvider() {
  return {
    provideHover(document, position) {
      const range = getDottedRange(document, position);
      if (!range) return undefined;
      const word = document.getText(range);
      const full = normalizeCallable(word);
      if (functions[full]) return hoverForFunction(full, functions[full]);
      if (full === "math.pi") return new vscode.Hover(markdown("`math.pi: float`\n\nPi constant."));
      if (namespaces.includes(full)) return new vscode.Hover(markdown(`\`${full}\`\n\nBuilt-in Snake namespace.`));
      if (keywords.includes(full)) return new vscode.Hover(markdown(`\`${full}\`\n\nSnake keyword.`));
      if (types.includes(full)) return new vscode.Hover(markdown(`\`${full}\`\n\nSnake type.`));
      const userFn = findFunctions(document).find(fn => fn.name === full);
      if (userFn) return new vscode.Hover(markdown(`\`${userFn.signature}\`\n\nUser-defined Snake function.`));
      return undefined;
    }
  };
}

function hoverForFunction(fullName, meta) {
  return new vscode.Hover(markdown(`\`${meta.label} -> ${meta.returns}\`\n\n${meta.documentation}`));
}

function markdown(text) {
  const md = new vscode.MarkdownString(text);
  md.isTrusted = false;
  return md;
}

function signatureProvider() {
  return {
    provideSignatureHelp(document, position) {
      const call = findCallBeforePosition(document, position);
      if (!call) return undefined;
      const full = normalizeCallable(call.name);
      const meta = functions[full] || findUserFunctionMeta(document, full);
      if (!meta) return undefined;

      const help = new vscode.SignatureHelp();
      const signature = new vscode.SignatureInformation(meta.label, meta.documentation);
      signature.parameters = meta.params.map(param => new vscode.ParameterInformation(param));
      help.signatures = [signature];
      help.activeSignature = 0;
      help.activeParameter = Math.min(call.activeParameter, Math.max(0, meta.params.length - 1));
      return help;
    }
  };
}

function formatterProvider() {
  return {
    provideDocumentFormattingEdits(document) {
      const range = new vscode.Range(document.positionAt(0), document.positionAt(document.getText().length));
      const formatted = formatWithSnakeCli(document);
      if (formatted !== undefined) {
        return [vscode.TextEdit.replace(range, formatted)];
      }
      const indentUnit = " ".repeat(Number(vscode.workspace.getConfiguration("editor", document.uri).get("tabSize")) || 4);
      return [vscode.TextEdit.replace(range, formatSnake(document.getText(), indentUnit))];
    }
  };
}

function formatWithSnakeCli(document) {
  const exe = findSnakeExecutable(document.uri);
  const tempDir = fs.mkdtempSync(path.join(os.tmpdir(), "snake-format-"));
  const tempFile = path.join(tempDir, path.basename(document.uri.fsPath) || "document.snk");
  try {
    fs.writeFileSync(tempFile, document.getText(), "utf8");
    cp.execFileSync(exe, ["format", tempFile], { windowsHide: true, timeout: 10000 });
    return fs.readFileSync(tempFile, "utf8");
  } catch (error) {
    output.appendLine("Snake formatter failed; using editor fallback formatter.");
    if (error && error.message) output.appendLine(error.message);
    return undefined;
  } finally {
    try {
      fs.rmSync(tempDir, { recursive: true, force: true });
    } catch (_) {
      // Best-effort cleanup.
    }
  }
}

function formatSnake(text, indentUnit) {
  const lines = text.replace(/\r\n/g, "\n").replace(/\r/g, "\n").split("\n");
  let indent = 0;
  const out = [];
  for (const originalLine of lines) {
    const raw = originalLine.replace(/\t/g, indentUnit).replace(/[ \t]+$/g, "");
    const trimmed = raw.trim();
    if (trimmed.length === 0) {
      out.push("");
      continue;
    }

    if (/^(else\b|else\s+if\b)/.test(trimmed)) {
      indent = Math.max(0, indent - 1);
    }

    out.push(indentUnit.repeat(indent) + normalizeInlineSpacing(trimmed));

    const withoutComment = stripComment(trimmed).trim();
    if (opensBlock(withoutComment)) {
      indent += 1;
    }
  }

  while (out.length > 1 && out[out.length - 1] === "" && out[out.length - 2] === "") {
    out.pop();
  }
  return out.join("\n");
}

function normalizeInlineSpacing(line) {
  if (line.startsWith("~~")) return line;
  let out = "";
  let inString = false;
  let escaped = false;
  for (let i = 0; i < line.length; i++) {
    const ch = line[i];
    if (inString) {
      out += ch;
      if (escaped) escaped = false;
      else if (ch === "\\") escaped = true;
      else if (ch === "\"") inString = false;
      continue;
    }
    if (ch === "\"") {
      inString = true;
      out += ch;
      continue;
    }
    out += ch;
  }
  return out
    .replace(/\s+then:/g, " then:")
    .replace(/\s+:/g, ":")
    .replace(/\s+,/g, ",")
    .replace(/,\s*/g, ", ");
}

function opensBlock(line) {
  return /^(if\b.*\bthen:|else\s+if\b.*\bthen:|else:|while\b.*\bthen:|fn\b.*\bthen:)$/.test(line);
}

function stripComment(line) {
  let inString = false;
  let escaped = false;
  for (let i = 0; i < line.length - 1; i++) {
    const ch = line[i];
    if (inString) {
      if (escaped) escaped = false;
      else if (ch === "\\") escaped = true;
      else if (ch === "\"") inString = false;
      continue;
    }
    if (ch === "\"") inString = true;
    else if (ch === "~" && line[i + 1] === "~") return line.slice(0, i);
  }
  return line;
}

function symbolProvider() {
  return {
    provideDocumentSymbols(document) {
      const symbols = [];
      for (const fn of findFunctions(document)) {
        symbols.push(new vscode.DocumentSymbol(fn.name, fn.signature, vscode.SymbolKind.Function, fn.range, fn.selectionRange));
      }
      for (const variable of findVariables(document)) {
        symbols.push(new vscode.DocumentSymbol(variable.name, variable.detail, vscode.SymbolKind.Variable, variable.range, variable.selectionRange));
      }
      return symbols;
    }
  };
}

function definitionProvider() {
  return {
    provideDefinition(document, position) {
      const range = document.getWordRangeAtPosition(position, /[A-Za-z_][A-Za-z0-9_]*/);
      if (!range) return undefined;
      const name = document.getText(range);
      const fn = findFunctions(document).find(candidate => candidate.name === name);
      if (fn) return new vscode.Location(document.uri, fn.selectionRange);
      const variable = findVariables(document).find(candidate => candidate.name === name);
      if (variable) return new vscode.Location(document.uri, variable.selectionRange);
      return undefined;
    }
  };
}

function codeLensProvider() {
  return {
    provideCodeLenses(document) {
      if (document.languageId !== "snake" || document.lineCount === 0) return [];
      const top = new vscode.Range(0, 0, 0, 0);
      return [
        new vscode.CodeLens(top, { title: "Run Snake file", command: "snake.runFile" }),
        new vscode.CodeLens(top, { title: "Check Snake file", command: "snake.checkFile" })
      ];
    }
  };
}

async function runCurrentFile() {
  const editor = vscode.window.activeTextEditor;
  if (!editor || editor.document.languageId !== "snake") return;
  await editor.document.save();
  const exe = findSnakeExecutable(editor.document.uri);
  const terminal = vscode.window.createTerminal("Snake");
  terminal.show();
  terminal.sendText(`${quoteForShell(exe)} run ${quoteForShell(editor.document.uri.fsPath)}`);
}

async function checkCurrentFile(showOutput) {
  const editor = vscode.window.activeTextEditor;
  if (!editor || editor.document.languageId !== "snake") return;
  await runCheck(editor.document, showOutput);
}

function restartDiagnostics() {
  diagnostics.clear();
  for (const document of vscode.workspace.textDocuments) {
    scheduleDiagnostics(document);
  }
}

function scheduleDiagnostics(document) {
  if (!document || document.languageId !== "snake" || document.uri.scheme !== "file") return;
  const key = document.uri.toString();
  if (checkTimers.has(key)) clearTimeout(checkTimers.get(key));
  checkTimers.set(key, setTimeout(() => runCheck(document, false), 500));
}

async function runCheck(document, showOutput) {
  if (document.languageId !== "snake" || document.uri.scheme !== "file") return;
  const exe = findSnakeExecutable(document.uri);
  const cwd = path.dirname(document.uri.fsPath);
  const tempDir = fs.mkdtempSync(path.join(os.tmpdir(), "snake-vscode-"));
  const tempFile = path.join(tempDir, path.basename(document.uri.fsPath) || "document.snk");
  fs.writeFileSync(tempFile, document.getText(), "utf8");

  return new Promise(resolve => {
    cp.execFile(exe, ["check", tempFile], { cwd, windowsHide: true, timeout: 10000 }, (error, stdout, stderr) => {
      try {
        fs.rmSync(tempDir, { recursive: true, force: true });
      } catch (_) {
        // Best-effort cleanup.
      }
      const combined = `${stdout || ""}${stderr || ""}`;
      if (showOutput) {
        output.clear();
        output.append(combined || `${path.basename(document.uri.fsPath)} is OK\n`);
        output.show(true);
      }
      if (error) {
        diagnostics.set(document.uri, parseSnakeDiagnostics(combined, document));
      } else {
        diagnostics.delete(document.uri);
      }
      resolve();
    });
  });
}

function parseSnakeDiagnostics(text, document) {
  if (!text.trim()) return [];
  const header = text.match(/Snake (Syntax|Type|Name|Runtime|Internal) Error in .+ at line (\d+), column (\d+)/);
  if (!header) {
    return [new vscode.Diagnostic(new vscode.Range(0, 0, 0, 1), text.trim(), vscode.DiagnosticSeverity.Error)];
  }
  const line = Math.max(0, Number(header[2]) - 1);
  const col = Math.max(0, Number(header[3]) - 1);
  const sourceLine = document.lineAt(Math.min(line, document.lineCount - 1));
  const range = new vscode.Range(line, Math.min(col, sourceLine.text.length), line, Math.min(sourceLine.text.length, col + 1));
  const lines = text.split(/\r?\n/);
  const blankBeforeMessage = lines.findIndex((value, index) => index > 3 && value.trim() === "");
  const message = (blankBeforeMessage >= 0 ? lines.slice(blankBeforeMessage + 1).join("\n") : text).trim();
  const diagnostic = new vscode.Diagnostic(range, message, vscode.DiagnosticSeverity.Error);
  diagnostic.source = "Snake";
  return [diagnostic];
}

function findSnakeExecutable(uri) {
  const configured = vscode.workspace.getConfiguration("snake", uri).get("executablePath");
  if (configured && fs.existsSync(configured)) return configured;

  const folders = vscode.workspace.workspaceFolders || [];
  for (const folder of folders) {
    const candidates = [
      path.join(folder.uri.fsPath, "build", "Release", "SNK.exe"),
      path.join(folder.uri.fsPath, "build", "Debug", "SNK.exe"),
      path.join(folder.uri.fsPath, "build", "SNK.exe")
    ];
    for (const candidate of candidates) {
      if (fs.existsSync(candidate)) return candidate;
    }
  }
  return "SNK.exe";
}

function quoteForShell(value) {
  return `"${String(value).replace(/"/g, "\\\"")}"`;
}

function findVariables(document) {
  const variables = [];
  const seen = new Set();
  for (let line = 0; line < document.lineCount; line++) {
    const text = stripComment(document.lineAt(line).text);
    const match = text.match(/^\s*([A-Za-z_][A-Za-z0-9_]*)\s*=/);
    if (!match || seen.has(match[1])) continue;
    seen.add(match[1]);
    const start = document.lineAt(line).text.indexOf(match[1]);
    const range = new vscode.Range(line, 0, line, document.lineAt(line).text.length);
    const selectionRange = new vscode.Range(line, start, line, start + match[1].length);
    variables.push({ name: match[1], detail: "Snake variable", range, selectionRange });
  }
  return variables;
}

function findFunctions(document) {
  const functionsFound = [];
  for (let line = 0; line < document.lineCount; line++) {
    const text = stripComment(document.lineAt(line).text);
    const match = text.match(/^\s*fn\s+([A-Za-z_][A-Za-z0-9_]*)\s*\(([^)]*)\)\s*->\s*([A-Za-z_][A-Za-z0-9_]*)\s+then:/);
    if (!match) continue;
    const name = match[1];
    const params = match[2].split(",").map(part => part.trim()).filter(Boolean);
    const argNames = params.map(part => part.split(":")[0].trim()).filter(Boolean);
    const snippetArgs = argNames.map((arg, index) => `\${${index + 1}:${arg}}`).join(", ");
    const signature = `fn ${name}(${match[2].trim()}) -> ${match[3]}`;
    const start = document.lineAt(line).text.indexOf(name);
    const range = new vscode.Range(line, 0, line, document.lineAt(line).text.length);
    const selectionRange = new vscode.Range(line, start, line, start + name.length);
    functionsFound.push({ name, signature, params: argNames, returnType: match[3], snippetArgs, range, selectionRange });
  }
  return functionsFound;
}

function findUserFunctionMeta(document, name) {
  const fn = findFunctions(document).find(candidate => candidate.name === name);
  if (!fn) return undefined;
  return {
    label: `${fn.name}(${fn.params.join(", ")})`,
    params: fn.params,
    returns: fn.returnType,
    documentation: "User-defined Snake function."
  };
}

function getDottedRange(document, position) {
  return document.getWordRangeAtPosition(position, /[A-Za-z_][A-Za-z0-9_]*(?:\.[A-Za-z_][A-Za-z0-9_]*)*/);
}

function normalizeCallable(word) {
  return word.replace(/\.$/, "");
}

function findCallBeforePosition(document, position) {
  const text = document.lineAt(position.line).text.slice(0, position.character);
  let depth = 0;
  for (let i = text.length - 1; i >= 0; i--) {
    const ch = text[i];
    if (ch === ")") depth++;
    if (ch === "(") {
      if (depth === 0) {
        const before = text.slice(0, i).trimEnd();
        const nameMatch = before.match(/([A-Za-z_][A-Za-z0-9_]*(?:\.[A-Za-z_][A-Za-z0-9_]*)*)$/);
        if (!nameMatch) return undefined;
        const argsText = text.slice(i + 1);
        return { name: nameMatch[1], activeParameter: countTopLevelCommas(argsText) };
      }
      depth--;
    }
  }
  return undefined;
}

function countTopLevelCommas(text) {
  let count = 0;
  let depth = 0;
  let inString = false;
  let escaped = false;
  for (const ch of text) {
    if (inString) {
      if (escaped) escaped = false;
      else if (ch === "\\") escaped = true;
      else if (ch === "\"") inString = false;
      continue;
    }
    if (ch === "\"") inString = true;
    else if (ch === "(" || ch === "[" || ch === "{") depth++;
    else if (ch === ")" || ch === "]" || ch === "}") depth = Math.max(0, depth - 1);
    else if (ch === "," && depth === 0) count++;
  }
  return count;
}

module.exports = { activate, deactivate };
