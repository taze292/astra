const Program = new URL("../WebAssembly/astra.wasm?v=19df94ee", import.meta.url).href;
let Loading = null;

export function LoadAstra() {
    Loading ??= import("../WebAssembly/astra.js?v=19df94ee").then((Module) => Module.default({ locateFile: () => Program }));
    return Loading;
}

// Passing a dropped file to the decompiler page

const DroppedFile = "dropped-file";

export async function KeepFile(File) {
    const Storage = await caches.open("astra");
    await Storage.put(DroppedFile, new Response(File, { headers: { "X-File-Name": encodeURIComponent(File.name) } }));
}

export async function TakeFile() {
    if (!window.caches) return null;
    const Storage = await caches.open("astra");
    const Kept = await Storage.match(DroppedFile);
    if (!Kept) return null;
    await Storage.delete(DroppedFile);
    return new File([await Kept.blob()], decodeURIComponent(Kept.headers.get("X-File-Name")));
}
