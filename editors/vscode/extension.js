// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

// Starts gsc-lsp and connects it to the editor. Everything the editor shows comes
// from the server: this file only launches it and passes the settings on.

const vscode = require('vscode');
const { LanguageClient } = require('vscode-languageclient/node');

let client;

// what the server is told about the scripts, on start and when a setting changes
function options() {
    const cfg = vscode.workspace.getConfiguration('gsc');

    return { game: cfg.get('game'), system: cfg.get('system'), workdir: cfg.get('workdir'), dumps: cfg.get('dumps') };
}

async function start() {
    const command = vscode.workspace.getConfiguration('gsc').get('serverPath') || 'gsc-lsp';

    client = new LanguageClient('gsc', 'GSC Language Server', { command, args: [] }, {
        documentSelector: [{ scheme: 'file', language: 'gsc' }],
        initializationOptions: options(),
        // a script that changes on disk changes what the ones including it read
        synchronize: { fileEvents: vscode.workspace.createFileSystemWatcher('**/*.{gsc,csc,gsh}') },
    });

    try {
        await client.start();
    } catch (error) {
        client = undefined;
        vscode.window.showErrorMessage(`GSC: could not start '${command}'. Set "gsc.serverPath" to the gsc-lsp executable. (${error.message})`);
    }
}

async function stop() {
    const running = client;

    client = undefined;

    if (running) {
        await running.stop();
    }
}

async function activate(context) {
    context.subscriptions.push(vscode.commands.registerCommand('gsc.restartServer', async () => {
        await stop();
        await start();
    }));

    context.subscriptions.push(vscode.workspace.onDidChangeConfiguration(async (event) => {
        if (event.affectsConfiguration('gsc.serverPath')) {
            await stop();
            await start();
        } else if (event.affectsConfiguration('gsc') && client) {
            await client.sendNotification('workspace/didChangeConfiguration', { settings: { gsc: options() } });
        }
    }));

    await start();
}

module.exports = { activate, deactivate: stop };
