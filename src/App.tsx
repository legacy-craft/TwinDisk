import {useState} from 'react';
import {
  Check,
  Copy,
  Download,
  FileCode2,
  FileText,
  GitBranch,
  Package,
  Terminal,
} from 'lucide-react';
import mainCppRaw from '../main.cpp?raw';
import workflowYmlRaw from '../.github/workflows/build.yml?raw';
import installerIssRaw from '../installer/TwinDisk.iss?raw';
import readmeMdRaw from '../README.md?raw';

type FileTab = 'main.cpp' | 'build.yml' | 'TwinDisk.iss' | 'README.md';

const FILES: Record<
  FileTab,
  {label: string; path: string; downloadName: string; content: string}
> = {
  'main.cpp': {
    label: 'main.cpp',
    path: 'main.cpp',
    downloadName: 'main.cpp',
    content: mainCppRaw,
  },
  'build.yml': {
    label: '.github/workflows/build.yml',
    path: '.github/workflows/build.yml',
    downloadName: 'build.yml',
    content: workflowYmlRaw,
  },
  'TwinDisk.iss': {
    label: 'installer/TwinDisk.iss',
    path: 'installer/TwinDisk.iss',
    downloadName: 'TwinDisk.iss',
    content: installerIssRaw,
  },
  'README.md': {
    label: 'README.md',
    path: 'README.md',
    downloadName: 'README.md',
    content: readmeMdRaw,
  },
};

export default function App() {
  const [activeTab, setActiveTab] = useState<FileTab>('main.cpp');
  const [copied, setCopied] = useState(false);

  const currentFile = FILES[activeTab];

  const handleCopy = async () => {
    await navigator.clipboard.writeText(currentFile.content);
    setCopied(true);
    setTimeout(() => setCopied(false), 1800);
  };

  const handleDownload = () => {
    const blob = new Blob([currentFile.content], {
      type: 'text/plain;charset=utf-8',
    });
    const url = URL.createObjectURL(blob);
    const a = document.createElement('a');
    a.href = url;
    a.download = currentFile.downloadName;
    document.body.appendChild(a);
    a.click();
    a.remove();
    URL.revokeObjectURL(url);
  };

  return (
    <div className="min-h-screen bg-slate-50 text-slate-900 flex flex-col">
      <header className="bg-white border-b border-slate-200 px-6 py-4 flex flex-wrap items-center justify-between gap-4">
        <div>
          <h1 className="text-xl font-semibold text-slate-900">
            TwinDisk — Win32 C++20, Installer &amp; GitHub Actions (GPLv3)
          </h1>
          <p className="text-sm text-slate-600 mt-0.5">
            Multilingua (EN, FR, IT, ES, DE, SV), ottimizzato per SMB/VPN e privo di dipendenze da explorer.exe.
          </p>
        </div>
        <div className="flex items-center gap-2 text-xs text-slate-600 bg-slate-100 border border-slate-200 rounded-md px-3 py-2 font-mono">
          <Terminal className="w-4 h-4 text-slate-500 shrink-0" />
          <span>
            cl.exe /std:c++20 /O2 /W4 /WX /utf-8 main.cpp /Fe:TwinDisk.exe /link gdiplus.lib mpr.lib
          </span>
        </div>
      </header>

      <main className="flex-1 max-w-6xl w-full mx-auto p-6 flex flex-col gap-4">
        <div className="flex flex-wrap items-center justify-between gap-3">
          <div className="flex flex-wrap items-center gap-2">
            <button
              type="button"
              onClick={() => setActiveTab('main.cpp')}
              className={`inline-flex items-center gap-2 px-3.5 py-2 rounded-md text-sm font-medium border transition-colors ${
                activeTab === 'main.cpp'
                  ? 'bg-slate-900 text-white border-slate-900'
                  : 'bg-white text-slate-700 border-slate-300 hover:bg-slate-100'
              }`}
            >
              <FileCode2 className="w-4 h-4" />
              main.cpp
            </button>
            <button
              type="button"
              onClick={() => setActiveTab('build.yml')}
              className={`inline-flex items-center gap-2 px-3.5 py-2 rounded-md text-sm font-medium border transition-colors ${
                activeTab === 'build.yml'
                  ? 'bg-slate-900 text-white border-slate-900'
                  : 'bg-white text-slate-700 border-slate-300 hover:bg-slate-100'
              }`}
            >
              <GitBranch className="w-4 h-4" />
              build.yml
            </button>
            <button
              type="button"
              onClick={() => setActiveTab('TwinDisk.iss')}
              className={`inline-flex items-center gap-2 px-3.5 py-2 rounded-md text-sm font-medium border transition-colors ${
                activeTab === 'TwinDisk.iss'
                  ? 'bg-slate-900 text-white border-slate-900'
                  : 'bg-white text-slate-700 border-slate-300 hover:bg-slate-100'
              }`}
            >
              <Package className="w-4 h-4" />
              installer/TwinDisk.iss
            </button>
            <button
              type="button"
              onClick={() => setActiveTab('README.md')}
              className={`inline-flex items-center gap-2 px-3.5 py-2 rounded-md text-sm font-medium border transition-colors ${
                activeTab === 'README.md'
                  ? 'bg-slate-900 text-white border-slate-900'
                  : 'bg-white text-slate-700 border-slate-300 hover:bg-slate-100'
              }`}
            >
              <FileText className="w-4 h-4" />
              README.md
            </button>
          </div>

          <div className="flex items-center gap-2">
            <button
              type="button"
              onClick={handleCopy}
              className="inline-flex items-center gap-1.5 px-3 py-2 rounded-md text-sm font-medium bg-white text-slate-700 border border-slate-300 hover:bg-slate-100"
            >
              {copied ? (
                <>
                  <Check className="w-4 h-4 text-emerald-600" />
                  Copiato
                </>
              ) : (
                <>
                  <Copy className="w-4 h-4" />
                  Copia
                </>
              )}
            </button>
            <button
              type="button"
              onClick={handleDownload}
              className="inline-flex items-center gap-1.5 px-3 py-2 rounded-md text-sm font-medium bg-blue-600 text-white hover:bg-blue-700"
            >
              <Download className="w-4 h-4" />
              Scarica {currentFile.downloadName}
            </button>
          </div>
        </div>

        <div className="bg-slate-950 text-slate-100 rounded-lg border border-slate-800 overflow-hidden flex-1 flex flex-col">
          <div className="px-4 py-2 bg-slate-900 border-b border-slate-800 text-xs font-mono text-slate-400">
            {currentFile.path}
          </div>
          <pre className="p-4 text-xs font-mono overflow-auto max-h-[70vh] leading-relaxed">
            <code>{currentFile.content}</code>
          </pre>
        </div>
      </main>
    </div>
  );
}
