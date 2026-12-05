// spl Zed extension — thin glue around the pure C language server (spl-lsp).
// All the real work happens in ../../lsp/main.c; this extension only tells
// Zed where to find the server binary.
use zed_extension_api::{self as zed, LanguageServerId, Result};

struct SplExtension;

impl zed::Extension for SplExtension {
    fn new() -> Self {
        SplExtension
    }

    fn language_server_command(
        &mut self,
        _language_server_id: &LanguageServerId,
        _worktree: &zed::Worktree,
    ) -> Result<zed::Command> {
        // spl-lsp must be on $PATH (installed with `make` in the SPL repo).
        Ok(zed::Command {
            command: "spl-lsp".to_string(),
            args: vec![],
            env: vec![],
        })
    }
}

zed::register_extension!(SplExtension);
