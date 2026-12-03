use zed_extension_api as zed;

struct SplExtension;

impl zed::Extension for SplExtension {
    fn new() -> Self {
        Self
    }

    fn language_server_command(
        &mut self,
        _language_server_id: &zed::LanguageServerId,
        worktree: &zed::Worktree,
    ) -> zed::Result<zed::Command> {
        let path = worktree
            .which("spl-lsp")
            .unwrap_or_else(|| "/home/dxn1/.local/bin/spl-lsp".to_string());

        Ok(zed::Command {
            command: path,
            args: vec![],
            env: Default::default(),
        })
    }
}

zed::register_extension!(SplExtension);
