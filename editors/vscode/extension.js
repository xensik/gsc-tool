// Copyright 2026 xensik. All rights reserved.
//
// Use of this source code is governed by a GNU GPLv3 license
// that can be found in the LICENSE file.

// Starts gsc-lsp and connects it to the editor. Everything the editor shows comes
// from the server: this file only launches it and passes the settings on.

const vscode = require('vscode');
const { LanguageClient } = require('vscode-languageclient/node');

let client;
let status;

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

// the game and system the scripts are read as, shown while a script is in front
function show() {
    const cfg = vscode.workspace.getConfiguration('gsc');
    const editor = vscode.window.activeTextEditor;

    status.text = `$(file-code) ${cfg.get('game')} ${cfg.get('system')}`;

    if (editor && editor.document.languageId === 'gsc') {
        status.show();
    } else {
        status.hide();
    }
}

// the games come from the setting's own list, so there is one place to add one
async function pick(context) {
    const games = context.extension.packageJSON.contributes.configuration.properties['gsc.game'].enum;
    const cfg = vscode.workspace.getConfiguration('gsc');
    const current = cfg.get('game');
    const items = games.map((game) => ({ label: game, description: game === current ? 'current' : undefined }));
    const choice = await vscode.window.showQuickPick(items, { placeHolder: 'The game the scripts are written for' });

    if (choice) {
        // a workspace keeps its own game, a lone file changes the default
        const target = vscode.workspace.workspaceFolders ? vscode.ConfigurationTarget.Workspace : vscode.ConfigurationTarget.Global;

        await cfg.update('game', choice.label, target);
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
    status = vscode.window.createStatusBarItem(vscode.StatusBarAlignment.Right, 100);
    status.command = 'gsc.selectGame';
    status.tooltip = 'GSC: the game and system the scripts are read as. Click to change the game.';
    context.subscriptions.push(status);
    context.subscriptions.push(vscode.window.onDidChangeActiveTextEditor(show));
    show();

    context.subscriptions.push(vscode.commands.registerCommand('gsc.selectGame', () => pick(context)));
    context.subscriptions.push(vscode.commands.registerCommand('gsc.restartServer', async () => {
        await stop();
        await start();
    }));

    context.subscriptions.push(vscode.workspace.onDidChangeConfiguration(async (event) => {
        if (event.affectsConfiguration('gsc')) {
            show();
        }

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
