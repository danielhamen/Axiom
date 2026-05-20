use zed_extension_api as zed;

struct AxiomExtension;

impl zed::Extension for AxiomExtension {
    fn new() -> Self {
        Self
    }

    fn language_server_command(
        &mut self,
        _language_server_id: &zed::LanguageServerId,
        worktree: &zed::Worktree,
    ) -> zed::Result<zed::Command> {
        let python = worktree
            .which("python3")
            .ok_or_else(|| "python3 is required to run the Axiom language server".to_string())?;
        let extension_root = env!("CARGO_MANIFEST_DIR").to_string();
        Ok(zed::Command {
            command: python,
            args: vec![format!("{extension_root}/server/axiom_lsp.py")],
            env: vec![
                ("AXIOM_ZED_EXTENSION_ROOT".to_string(), extension_root),
                ("AXIOM_WORKTREE_ROOT".to_string(), worktree.root_path()),
            ],
        })
    }

    fn language_server_initialization_options(
        &mut self,
        _language_server_id: &zed::LanguageServerId,
        worktree: &zed::Worktree,
    ) -> zed::Result<Option<zed::serde_json::Value>> {
        let extension_root = env!("CARGO_MANIFEST_DIR").to_string();
        Ok(Some(zed::serde_json::json!({
            "extensionRoot": extension_root,
            "worktreeRoot": worktree.root_path(),
            "stdlibRoot": format!("{}/../../stdlib", extension_root),
        })))
    }
}

zed::register_extension!(AxiomExtension);
