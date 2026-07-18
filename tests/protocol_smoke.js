"use strict";

const cp = require("child_process");
const path = require("path");

const executable = process.argv[2];
const debugProgram = path.resolve(process.argv[3]);
if (!executable || !debugProgram) throw new Error("usage: node protocol_smoke.js <SNK.exe> <program.snk>");

class ProtocolClient {
  constructor(command) {
    this.process = cp.spawn(executable, [command], { windowsHide: true, stdio: ["pipe", "pipe", "pipe"] });
    this.buffer = Buffer.alloc(0);
    this.messages = [];
    this.waiters = [];
    this.stderr = "";
    this.process.stdout.on("data", data => { this.buffer = Buffer.concat([this.buffer, data]); this.consume(); });
    this.process.stderr.on("data", data => { this.stderr += data.toString("utf8"); });
  }

  send(message) {
    const body = Buffer.from(JSON.stringify(message), "utf8");
    this.process.stdin.write(`Content-Length: ${body.length}\r\n\r\n`);
    this.process.stdin.write(body);
  }

  consume() {
    while (true) {
      const end = this.buffer.indexOf("\r\n\r\n");
      if (end < 0) return;
      const match = this.buffer.subarray(0, end).toString("ascii").match(/Content-Length:\s*(\d+)/i);
      if (!match) throw new Error("protocol response omitted Content-Length");
      const length = Number(match[1]);
      if (this.buffer.length < end + 4 + length) return;
      const message = JSON.parse(this.buffer.subarray(end + 4, end + 4 + length).toString("utf8"));
      this.buffer = this.buffer.subarray(end + 4 + length);
      const waiter = this.waiters.findIndex(item => item.predicate(message));
      if (waiter >= 0) {
        const [item] = this.waiters.splice(waiter, 1);
        item.resolve(message);
      } else {
        this.messages.push(message);
      }
    }
  }

  wait(predicate, label) {
    const existing = this.messages.findIndex(predicate);
    if (existing >= 0) return Promise.resolve(this.messages.splice(existing, 1)[0]);
    return new Promise((resolve, reject) => {
      const timer = setTimeout(() => reject(new Error(`timed out waiting for ${label}; stderr=${this.stderr}`)), 10000);
      this.waiters.push({ predicate, resolve: value => { clearTimeout(timer); resolve(value); } });
    });
  }

  close() {
    this.process.stdin.end();
    setTimeout(() => { if (!this.process.killed) this.process.kill(); }, 500).unref();
  }
}

async function testLsp() {
  const client = new ProtocolClient("language-server");
  client.send({ jsonrpc: "2.0", id: 1, method: "initialize", params: { capabilities: {} } });
  const initialized = await client.wait(message => message.id === 1, "LSP initialize response");
  if (!initialized.result || !initialized.result.capabilities.definitionProvider) throw new Error("LSP capabilities missing");
  client.send({ jsonrpc: "2.0", method: "initialized", params: {} });
  const uri = "file:///C:/snake/process-smoke.snk";
  const text = "value = int(1)\nanswer = missing(value)\n";
  client.send({ jsonrpc: "2.0", method: "textDocument/didOpen", params: {
    textDocument: { uri, languageId: "snake", version: 1, text }
  }});
  const diagnostics = await client.wait(message => message.method === "textDocument/publishDiagnostics", "LSP diagnostics");
  if (!diagnostics.params.diagnostics.length) throw new Error("LSP did not publish an error");
  client.send({ jsonrpc: "2.0", id: 2, method: "textDocument/completion", params: {
    textDocument: { uri }, position: { line: 1, character: 3 }
  }});
  const completion = await client.wait(message => message.id === 2, "LSP completion");
  if (!Array.isArray(completion.result) || !completion.result.some(item => item.label === "json.parse")) {
    throw new Error("LSP completion omitted json.parse");
  }
  client.send({ jsonrpc: "2.0", id: 3, method: "shutdown", params: null });
  await client.wait(message => message.id === 3, "LSP shutdown");
  client.send({ jsonrpc: "2.0", method: "exit", params: null });
  client.close();
}

async function testDap() {
  const client = new ProtocolClient("debug-adapter");
  let seq = 1;
  const request = async (command, args = {}) => {
    const requestSeq = seq++;
    client.send({ seq: requestSeq, type: "request", command, arguments: args });
    const response = await client.wait(message => message.type === "response" && message.request_seq === requestSeq,
      `DAP ${command} response`);
    if (!response.success) throw new Error(`DAP ${command} failed: ${response.message}`);
    return response;
  };
  const event = name => client.wait(message => message.type === "event" && message.event === name, `DAP ${name} event`);

  const initPromise = event("initialized");
  await request("initialize", { adapterID: "snake", linesStartAt1: true, columnsStartAt1: true });
  await initPromise;
  await request("launch", { program: debugProgram, stopOnEntry: true, headless: true, args: [] });
  await request("setBreakpoints", { source: { path: debugProgram }, breakpoints: [{ line: 3 }] });
  const entryStop = event("stopped");
  await request("configurationDone");
  const stopped = await entryStop;
  if (stopped.body.reason !== "entry") throw new Error("DAP did not stop on entry");

  const stack = await request("stackTrace", { threadId: 1 });
  if (!stack.body.stackFrames.length) throw new Error("DAP stack trace is empty");
  const stepStop = event("stopped");
  await request("stepIn", { threadId: 1 });
  await stepStop;
  const functionStack = await request("stackTrace", { threadId: 1 });
  if (functionStack.body.stackFrames[0].name !== "calculate") throw new Error("DAP did not step into calculate");
  const scopeResponse = await request("scopes", { frameId: functionStack.body.stackFrames[0].id });
  const locals = scopeResponse.body.scopes.find(scope => scope.name === "Locals");
  const variables = await request("variables", { variablesReference: locals.variablesReference });
  if (!variables.body.variables.some(variable => variable.name === "value" && variable.value === "5")) {
    throw new Error("DAP locals omitted value=5");
  }

  const nextStop = event("stopped");
  await request("next", { threadId: 1 });
  await nextStop;
  const terminated = event("terminated");
  await request("continue", { threadId: 1 });
  await terminated;
  client.close();
}

(async () => {
  await testLsp();
  await testDap();
  process.stdout.write("Snake LSP and DAP process smoke tests passed\n");
})().catch(error => {
  process.stderr.write(`${error.stack || error}\n`);
  process.exitCode = 1;
});
