// Chromium's file pickers, which TypeScript's DOM library does not describe.
interface FilePickerOptions {
  id?: string;
  suggestedName?: string;
  excludeAcceptAllOption?: boolean;
  types?: { description: string; accept: Record<string, string[]> }[];
}

interface Window {
  showDirectoryPicker(options?: { mode?: "read" | "readwrite"; id?: string }): Promise<FileSystemDirectoryHandle>;
  showSaveFilePicker(options?: FilePickerOptions): Promise<FileSystemFileHandle>;
}
