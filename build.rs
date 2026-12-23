fn main() {
    println!("cargo:rerun-if-changed=panel.rc");
    println!("cargo:rerun-if-changed=panel.h");
    println!("cargo:rustc-cdylib-link-arg=/NOIMPLIB");
    println!("cargo:rustc-cdylib-link-arg=/NOEXP");
    println!("cargo:rustc-cdylib-link-arg=/EXPORT:DllCanUnloadNow,PRIVATE");
    println!("cargo:rustc-cdylib-link-arg=/EXPORT:DllGetClassObject,PRIVATE");
    embed_resource::compile_for_cdylib("panel.rc", embed_resource::NONE)
        .manifest_required()
        .unwrap();
}
