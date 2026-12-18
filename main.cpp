// TwinDisk - Native Win32 C++20 Single-Folder Synchronizer (VPN/SMB Optimized)
// License: GNU General Public License v3.0 (GPLv3)
// Compile (MSVC x64):
//   cl.exe /nologo /std:c++20 /O2 /W4 /WX /EHsc /utf-8 /DUNICODE /D_UNICODE main.cpp /Fe:TwinDisk.exe /link /SUBSYSTEM:WINDOWS user32.lib gdi32.lib gdiplus.lib comctl32.lib shell32.lib advapi32.lib mpr.lib

#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#define TWINDISK_WIDEN2(x) L##x
#define TWINDISK_WIDEN(x) TWINDISK_WIDEN2(x)
#define TWINDISK_STR2(x) #x
#define TWINDISK_STR(x) TWINDISK_STR2(x)
#ifndef TWINDISK_VERSION_RAW
#define TWINDISK_VERSION_RAW 1.0.0
#endif
#define TWINDISK_VERSION_STR TWINDISK_WIDEN(TWINDISK_STR(TWINDISK_VERSION_RAW))

#include <windows.h>
#include <commctrl.h>
#include <objidl.h>
#include <shellapi.h>
#include <winnetwk.h>

#include <algorithm>
#pragma warning(push, 3)
namespace Gdiplus {
    using std::min;
    using std::max;
}
#include <gdiplus.h>
#pragma warning(pop)
#include <array>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <cwctype>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#pragma comment(linker, "/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "mpr.lib")

namespace {

// -----------------------------------------------------------------------------
// Constants & Control IDs
// -----------------------------------------------------------------------------
constexpr WORD    IDI_APP_ICON       = 101;
constexpr wchar_t MAIN_WND_CLASS[]   = L"TwinDiskMainWindowClass";
constexpr wchar_t PICKER_WND_CLASS[] = L"TwinDiskFolderPickerClass";
constexpr wchar_t TOOLTIP_WND_CLASS[]= L"TwinDiskToolTipClass";
constexpr wchar_t REG_SUBKEY[]       = L"Software\\TwinDisk";
constexpr wchar_t REG_VAL_LEFT_DIR[] = L"LastLeftDir";
constexpr wchar_t REG_VAL_RIGHT_DIR[]= L"LastRightDir";
constexpr wchar_t REG_VAL_PK_SCOL[]  = L"PickerSortCol";
constexpr wchar_t REG_VAL_PK_SASC[]  = L"PickerSortAsc";

constexpr uint64_t FILETIME_TOLERANCE_2S     = 20000000ULL; // 2 seconds in 100ns units
constexpr uint64_t ORPHAN_TMP_MAX_AGE_100NS  = 3600ULL * 10000000ULL; // 1 hour safety window
constexpr uint64_t LARGE_FILE_THRESHOLD      = 1024ULL * 1024ULL; // 1 MB
constexpr size_t   COPY_BUF_SMALL_BYTES      = 256ULL * 1024ULL;  // 256 KB
constexpr size_t   COPY_BUF_LARGE_BYTES      = 1024ULL * 1024ULL; // 1 MB
constexpr size_t   COPY_WORKER_THREADS_LARGE = 4;
constexpr size_t   COPY_WORKER_THREADS_MAX   = 6;
constexpr int      VPN_TRANSIENT_RETRIES     = 3;

constexpr UINT WM_APP_SCAN_DONE     = WM_APP + 1;
constexpr UINT WM_APP_SYNC_DONE     = WM_APP + 2;
constexpr UINT WM_APP_AC_RESULTS    = WM_APP + 3;

constexpr UINT_PTR TIMER_AUTOCOMPLETE = 5001;
constexpr UINT_PTR TIMER_SCAN_UI      = 5002;
constexpr UINT_PTR TIMER_SYNC_UI      = 5003;
constexpr UINT_PTR TIMER_TOOLTIP_SHOW = 5004;
constexpr UINT_PTR TIMER_TOOLTIP_POLL = 5005;

enum ControlId : int {
    IDC_EDIT_LEFT = 1001,
    IDC_BTN_BROWSE_LEFT,
    IDC_BTN_SWAP,
    IDC_EDIT_RIGHT,
    IDC_BTN_BROWSE_RIGHT,
    IDC_BTN_COMPARE,
    IDC_CHK_SUBDIRS,
    IDC_CHK_ASYMMETRIC,
    IDC_BTN_SHOW_L2R,
    IDC_BTN_SHOW_EQ,
    IDC_BTN_SHOW_DIFF,
    IDC_BTN_SHOW_R2L,
    IDC_BTN_SHOW_DUPS,
    IDC_BTN_SHOW_SINGLES,
    IDC_BTN_SYNC,
    IDC_BTN_PAUSE,
    IDC_BTN_CANCEL,
    IDC_LBL_EXT,
    IDC_BTN_EXT_ALL,
    IDC_LISTVIEW,
    IDC_PROGRESS,
    IDC_STATUS_LABEL,
    IDC_AC_POPUP = 1900,
    IDC_EXT_BASE = 2000,

    // Folder Picker Modal IDs
    IDC_PK_EDIT_PATH = 3001,
    IDC_PK_BTN_GO,
    IDC_PK_BTN_UP,
    IDC_PK_TREE,
    IDC_PK_LIST,
    IDC_PK_LBL_SELECTED,
    IDC_PK_BTN_OK,
    IDC_PK_BTN_CANCEL
};

// -----------------------------------------------------------------------------
// Multilingual Localization (EN, FR, IT, ES, DE, SV)
// -----------------------------------------------------------------------------
enum class Lang : size_t {
    EN = 0,
    FR = 1,
    IT = 2,
    ES = 3,
    DE = 4,
    SV = 5,
    COUNT = 6
};

struct LangStrings {
    const wchar_t* code;
    const wchar_t* appSubtitle;
    const wchar_t* btnCompare;
    const wchar_t* chkSubdirs;
    const wchar_t* chkAsymmetric;
    const wchar_t* btnSync;
    const wchar_t* lblExtensions;
    const wchar_t* btnExtAll;
    const wchar_t* btnNoExt;
    const wchar_t* colNameLeft;
    const wchar_t* colSizeLeft;
    const wchar_t* colDateLeft;
    const wchar_t* colAction;
    const wchar_t* colDateRight;
    const wchar_t* colSizeRight;
    const wchar_t* colNameRight;
    const wchar_t* actionIgnore;
    const wchar_t* statusReadyIdle;
    const wchar_t* statusScanningFmt;
    const wchar_t* statusCancellingScan;
    const wchar_t* statusScanCancelled;
    const wchar_t* statusSyncingInit;
    const wchar_t* statusCancelling;
    const wchar_t* statusSummaryFmt;
    const wchar_t* statusMissingTargetHint;
    const wchar_t* statusSyncRateFmt;
    const wchar_t* msgEnterBothDirs;
    const wchar_t* msgSameDirs;
    const wchar_t* msgNothingToSync;
    const wchar_t* msgConfirmSyncTitle;
    const wchar_t* msgConfirmSyncFmt;
    const wchar_t* msgScanErrTitle;
    const wchar_t* msgUnknownScanErr;
    const wchar_t* msgSyncWarnTitle;
    const wchar_t* msgSyncWarnFmt;
    const wchar_t* msgConfirmCancelSync;
    const wchar_t* errFolderNotFound;
    const wchar_t* errScanCodeFmt;
    const wchar_t* errEnumCodeFmt;
    const wchar_t* errCopyAborted;
    const wchar_t* errCopyCodeFmt;
    const wchar_t* errSizeMismatchFmt;
    const wchar_t* errMkdirCodeFmt;
    const wchar_t* errDeleteCodeFmt;
    // Folder Picker
    const wchar_t* pkTitle;
    const wchar_t* pkGo;
    const wchar_t* pkUp;
    const wchar_t* pkColName;
    const wchar_t* pkColDate;
    const wchar_t* pkColType;
    const wchar_t* pkDriveLocal;
    const wchar_t* pkDriveRemote;
    const wchar_t* pkDriveRemovable;
    const wchar_t* pkDriveOptical;
    const wchar_t* pkDriveRam;
    const wchar_t* pkDriveGeneric;
    const wchar_t* pkFolderType;
    const wchar_t* pkSelectedPrefix;
    const wchar_t* pkSelectDriveHint;
    const wchar_t* pkBtnSelect;
    const wchar_t* pkBtnCancel;
    const wchar_t* pkInvalidFolder;
    // Pause / Resume & Toolbar Tooltips
    const wchar_t* statusPausedFmt;
    const wchar_t* overlayPausedFmt;
    const wchar_t* tipCompare;
    const wchar_t* tipShowL2R;
    const wchar_t* tipShowR2L;
    const wchar_t* tipShowDiff;
    const wchar_t* tipShowEq;
    const wchar_t* tipShowDups;
    const wchar_t* tipShowSingles;
    const wchar_t* tipSubdirs;
    const wchar_t* tipAsymmetric;
    const wchar_t* tipSync;
    const wchar_t* tipPause;
    const wchar_t* tipResume;
    const wchar_t* tipCancel;
    const wchar_t* tipSwap;
    const wchar_t* tipBrowseLeft;
    const wchar_t* tipBrowseRight;
};

constexpr std::array<LangStrings, static_cast<size_t>(Lang::COUNT)> kLangTable = {{
    // EN - English
    {
        L"en",
        L"Folder Synchronizer",
        L"Compare (F5)",
        L"Subdirs",
        L"Asymmetric",
        L"Synchronize",
        L"Extensions:",
        L"All",
        L"No ext.",
        L"Name (L)", L"Size (L)", L"Date (L)", L"Action", L"Date (R)", L"Size (R)", L"Name (R)",
        L"Ignore",
        L"Ready - Type (Tab Bash-complete), drop, or pick two folders and press Compare (F5)",
        L"Scanning... %.1fs | %zu files (%zu folders)",
        L"Cancelling scan...",
        L"Scan cancelled.",
        L"Synchronizing...",
        L"Cancelling synchronization...",
        L"Ready - %zu files in %llu ms (Identical: %zu, Diff: %zu, L only: %zu, R only: %zu) | Visible: %zu | %zu to sync",
        L" [New folder will be created on Sync]",
        L"Sync: %d / %d (%s / %s) | %s | ETA: %s",
        L"Enter both Left and Right folder paths before comparing.",
        L"The two selected folders are identical. Please choose two distinct folders.",
        L"No visible files with an active action (->, <-, X) to synchronize.",
        L"Confirm Synchronization",
        L"Synchronize the %zu currently visible and filtered files?\n\n  -> Copy Left -> Right: %zu\n  <- Copy Right -> Left: %zu\n  X  Delete on Right (Mirror): %zu",
        L"TwinDisk - Scan Error",
        L"Unknown error during folder scan.",
        L"TwinDisk - Sync Warnings",
        L"Synchronization finished with %zu errors:\n\n",
        L"Synchronization is in progress. Cancel and close?",
        L"Folder not found or inaccessible: ",
        L"Scan error (%lu): %s",
        L"Enumeration error (%lu): %s",
        L"Operation cancelled: ",
        L"Copy error (%lu): %s",
        L"Size verification failed (%llu vs %llu bytes): %s",
        L"Cannot create folder (%lu): %s",
        L"Delete error (%lu): %s",
        L"Select Folder",
        L"\u21B5",
        L"\u2191",
        L"Name / Drive",
        L"Date Modified",
        L"Type",
        L"Local disk",
        L"Network drive (SMB)",
        L"Removable drive",
        L"Optical drive",
        L"RAM disk",
        L"Drive",
        L"Folder",
        L"Selected folder: ",
        L"(select a drive)",
        L"Select folder",
        L"Cancel",
        L"Please select a valid folder.",
        L"Paused: %d / %d (%s / %s) - Click Resume to continue",
        L"%d%% \u2022 PAUSED",
        L"Compare Left and Right folders (F5)",
        L"Show files to copy Left \u2192 Right",
        L"Show files to copy Right \u2192 Left",
        L"Show different files (\u2260)",
        L"Show identical files (=)",
        L"Show duplicate files (present on both sides)",
        L"Show single files (present on one side only)",
        L"Include subfolders (recursive scan)",
        L"Asymmetric mode (Mirror: delete orphans on right)",
        L"Synchronize visible filtered files",
        L"Pause synchronization",
        L"Resume synchronization",
        L"Cancel current operation",
        L"Swap Left and Right folders",
        L"Browse Left folder",
        L"Browse Right folder"
    },
    // FR - Français
    {
        L"fr",
        L"Synchronisation de Dossiers",
        L"Comparer (F5)",
        L"Sous-doss.",
        L"Asym\u00E9trique",
        L"Synchroniser",
        L"Extensions :",
        L"Toutes",
        L"Sans ext.",
        L"Nom (G)", L"Taille (G)", L"Date (G)", L"Action", L"Date (D)", L"Taille (D)", L"Nom (D)",
        L"Ignorer",
        L"Pr\u00EAt - Saisissez (Tab), d\u00E9posez ou choisissez deux dossiers puis Comparer (F5)",
        L"Analyse... %.1fs | %zu fichiers (%zu dossiers)",
        L"Annulation de l'analyse...",
        L"Analyse annul\u00E9e.",
        L"Synchronisation en cours...",
        L"Annulation de la synchronisation...",
        L"Pr\u00EAt - %zu fichiers en %llu ms (\u00C9gaux : %zu, Diff. : %zu, G seul : %zu, D seul : %zu) | Visibles : %zu | %zu s\u00E9lectionn\u00E9s",
        L" [Nouveau dossier cr\u00E9\u00E9 \u00E0 la synchro]",
        L"Synchro : %d / %d (%s / %s) | %s | Restant : %s",
        L"Veuillez saisir les deux chemins (Gauche et Droite) avant de comparer.",
        L"Les deux dossiers s\u00E9lectionn\u00E9s sont identiques. Choisissez deux dossiers distincts.",
        L"Aucun fichier visible avec une action active (->, <-, X) \u00E0 synchroniser.",
        L"Confirmer la synchronisation",
        L"Synchroniser les %zu fichiers actuellement visibles et filtr\u00E9s ?\n\n  -> Copier Gauche -> Droite : %zu\n  <- Copier Droite -> Gauche : %zu\n  X  Supprimer \u00E0 Droite (Miroir) : %zu",
        L"TwinDisk - Erreur d'analyse",
        L"Erreur inconnue lors de l'analyse.",
        L"TwinDisk - Avertissements",
        L"Synchronisation termin\u00E9e avec %zu erreurs :\n\n",
        L"Synchronisation en cours. Annuler et fermer ?",
        L"Dossier introuvable ou inaccessible : ",
        L"Erreur d'analyse (%lu) : %s",
        L"Erreur d'\u00E9num\u00E9ration (%lu) : %s",
        L"Op\u00E9ration annul\u00E9e : ",
        L"Erreur de copie (%lu) : %s",
        L"\u00C9chec v\u00E9rification taille (%llu vs %llu octets) : %s",
        L"Impossible de cr\u00E9er le dossier (%lu) : %s",
        L"Erreur de suppression (%lu) : %s",
        L"S\u00E9lectionner un dossier",
        L"\u21B5",
        L"\u2191",
        L"Nom / Lecteur",
        L"Modifi\u00E9 le",
        L"Type",
        L"Disque local",
        L"Lecteur r\u00E9seau (SMB)",
        L"Lecteur amovible",
        L"Lecteur optique",
        L"Disque RAM",
        L"Lecteur",
        L"Dossier",
        L"Dossier s\u00E9lectionn\u00E9 : ",
        L"(s\u00E9lectionnez un lecteur)",
        L"S\u00E9lectionner",
        L"Annuler",
        L"Veuillez s\u00E9lectionner un dossier valide.",
        L"En pause : %d / %d (%s / %s) - Cliquez sur Reprendre pour continuer",
        L"%d%% \u2022 PAUSE",
        L"Comparer les dossiers Gauche et Droite (F5)",
        L"Afficher les fichiers \u00E0 copier \u00E0 droite (G \u2192 D)",
        L"Afficher les fichiers \u00E0 copier \u00E0 gauche (D \u2192 G)",
        L"Afficher les fichiers diff\u00E9rents (\u2260)",
        L"Afficher les fichiers identiques (=)",
        L"Afficher les doublons (pr\u00E9sents des deux c\u00F4t\u00E9s)",
        L"Afficher les fichiers uniques (d'un seul c\u00F4t\u00E9)",
        L"Inclure les sous-dossiers (analyse r\u00E9cursive)",
        L"Mode asym\u00E9trique (Miroir : supprime les orphelins \u00E0 droite)",
        L"Synchroniser les fichiers visibles filtr\u00E9s",
        L"Mettre en pause la synchronisation",
        L"Reprendre la synchronisation",
        L"Annuler l'op\u00E9ration en cours",
        L"Inverser les dossiers Gauche et Droite",
        L"Parcourir le dossier Gauche",
        L"Parcourir le dossier Droite"
    },
    // IT - Italiano
    {
        L"it",
        L"Sincronizzazione Cartelle",
        L"Confronta (F5)",
        L"Sottocartelle",
        L"Asimmetrico",
        L"Sincronizza",
        L"Estensioni:",
        L"Tutte",
        L"Senza est.",
        L"Nome Sx", L"Dim. Sx", L"Data Sx", L"Azione", L"Data Dx", L"Dim. Dx", L"Nome Dx",
        L"Ignora",
        L"Pronto - Scrivi (Tab autocompleta), trascina o scegli due cartelle e premi Confronta (F5)",
        L"Scansione... %.1fs | %zu file (%zu cartelle)",
        L"Annullamento scansione...",
        L"Scansione annullata.",
        L"Sincronizzazione in corso...",
        L"Annullamento sincronizzazione in corso...",
        L"Pronto - %zu file in %llu ms (Identici: %zu, Diversi: %zu, Solo Sx: %zu, Solo Dx: %zu) | Visibili: %zu | %zu da sincronizzare",
        L" [Nuova cartella creata al Sync]",
        L"Sync: %d / %d (%s / %s) | %s | Rimasti: %s",
        L"Inserisci entrambi i percorsi (Sinistro e Destro) prima di confrontare.",
        L"Le due cartelle selezionate coincidono. Scegli due cartelle distinte.",
        L"Nessun file visibile con azione attiva (->, <-, X) da sincronizzare.",
        L"Conferma Sincronizzazione",
        L"Confermi la sincronizzazione dei %zu file attualmente visibili e filtrati?\n\n  -> Copia Sx -> Dx: %zu\n  <- Copia Dx -> Sx: %zu\n  X  Elimina a Dx (Mirror): %zu",
        L"TwinDisk - Errore Scansione",
        L"Errore sconosciuto durante la scansione.",
        L"TwinDisk - Avvisi Sincronizzazione",
        L"Sincronizzazione completata con %zu errori:\n\n",
        L"Sincronizzazione in corso. Annullare e chiudere?",
        L"Cartella non trovata o non accessibile: ",
        L"Errore scansione (%lu): %s",
        L"Errore durante l'enumerazione (%lu): %s",
        L"Operazione annullata: ",
        L"Errore copia (%lu): %s",
        L"Verifica dimensione fallita (%llu vs %llu byte): %s",
        L"Impossibile creare la cartella (%lu): %s",
        L"Errore eliminazione (%lu): %s",
        L"Seleziona Cartella",
        L"\u21B5",
        L"\u2191",
        L"Nome / Unit\u00E0",
        L"Data modifica",
        L"Tipo",
        L"Disco locale",
        L"Unit\u00E0 di rete (SMB)",
        L"Unit\u00E0 rimovibile",
        L"Unit\u00E0 ottica",
        L"Disco RAM",
        L"Unit\u00E0",
        L"Cartella",
        L"Cartella selezionata: ",
        L"(seleziona un'unit\u00E0)",
        L"Seleziona cartella",
        L"Annulla",
        L"Seleziona una cartella valida.",
        L"In pausa: %d / %d (%s / %s) - Premi Riprendi per continuare",
        L"%d%% \u2022 PAUSA",
        L"Confronta le cartelle Sinistra e Destra (F5)",
        L"Mostra file da copiare a destra (Sx \u2192 Dx)",
        L"Mostra file da copiare a sinistra (Dx \u2192 Sx)",
        L"Mostra file diversi (\u2260)",
        L"Mostra file identici (=)",
        L"Mostra duplicati (presenti su entrambi i lati)",
        L"Mostra file singoli (presenti solo da un lato)",
        L"Includi sottocartelle (scansione ricorsiva)",
        L"Modalit\u00E0 asimmetrica (Mirror: elimina orfani a destra)",
        L"Sincronizza i file visibili filtrati",
        L"Metti in pausa la sincronizzazione",
        L"Riprendi la sincronizzazione",
        L"Annulla l'operazione in corso",
        L"Scambia le cartelle Sinistra e Destra",
        L"Sfoglia cartella Sinistra",
        L"Sfoglia cartella Destra"
    },
    // ES - Español
    {
        L"es",
        L"Sincronizaci\u00F3n de Carpetas",
        L"Comparar (F5)",
        L"Subcarpetas",
        L"Asim\u00E9trico",
        L"Sincronizar",
        L"Extensiones:",
        L"Todas",
        L"Sin ext.",
        L"Nombre (Iz)", L"Tama\u00F1o (Iz)", L"Fecha (Iz)", L"Acci\u00F3n", L"Fecha (De)", L"Tama\u00F1o (De)", L"Nombre (De)",
        L"Ignorar",
        L"Listo - Escriba (Tab autocompleta), arrastre o elija dos carpetas y pulse Comparar (F5)",
        L"Escaneando... %.1fs | %zu archivos (%zu carpetas)",
        L"Cancelando escaneo...",
        L"Escaneo cancelado.",
        L"Sincronizando...",
        L"Cancelando sincronizaci\u00F3n...",
        L"Listo - %zu archivos en %llu ms (Iguales: %zu, Dif.: %zu, Izq.: %zu, Der.: %zu) | Visibles: %zu | %zu selec.",
        L" [Nueva carpeta creada al sincronizar]",
        L"Sinc.: %d / %d (%s / %s) | %s | Restante: %s",
        L"Introduzca ambas rutas (Izquierda y Derecha) antes de comparar.",
        L"Las dos carpetas seleccionadas son iguales. Elija dos carpetas distintas.",
        L"No hay archivos visibles con una acci\u00F3n activa (->, <-, X) para sincronizar.",
        L"Confirmar sincronizaci\u00F3n",
        L"\u00BFSincronizar los %zu archivos actualmente visibles y filtrados?\n\n  -> Copiar Izq. -> Der.: %zu\n  <- Copiar Der. -> Izq.: %zu\n  X  Eliminar en Der. (Espejo): %zu",
        L"TwinDisk - Error de escaneo",
        L"Error desconocido durante el escaneo.",
        L"TwinDisk - Avisos de sincronizaci\u00F3n",
        L"Sincronizaci\u00F3n completada con %zu errores:\n\n",
        L"Sincronizaci\u00F3n en curso. \u00BFCancelar y cerrar?",
        L"Carpeta no encontrada o inaccesible: ",
        L"Error de escaneo (%lu): %s",
        L"Error de enumeraci\u00F3n (%lu): %s",
        L"Operaci\u00F3n cancelada: ",
        L"Error de copia (%lu): %s",
        L"Error verificaci\u00F3n tama\u00F1o (%llu vs %llu bytes): %s",
        L"No se puede crear carpeta (%lu): %s",
        L"Error al eliminar (%lu): %s",
        L"Seleccionar carpeta",
        L"\u21B5",
        L"\u2191",
        L"Nombre / Unidad",
        L"Fecha modif.",
        L"Tipo",
        L"Disco local",
        L"Unidad de red (SMB)",
        L"Unidad extra\u00EDble",
        L"Unidad \u00F3ptica",
        L"Disco RAM",
        L"Unidad",
        L"Carpeta",
        L"Carpeta seleccionada: ",
        L"(seleccione una unidad)",
        L"Seleccionar carpeta",
        L"Cancelar",
        L"Seleccione una carpeta v\u00E1lida.",
        L"En pausa: %d / %d (%s / %s) - Pulse Reanudar para continuar",
        L"%d%% \u2022 PAUSA",
        L"Comparar las carpetas Izquierda y Derecha (F5)",
        L"Mostrar archivos para copiar a la derecha (Iz \u2192 De)",
        L"Mostrar archivos para copiar a la izquierda (De \u2192 Iz)",
        L"Mostrar archivos diferentes (\u2260)",
        L"Mostrar archivos id\u00E9nticos (=)",
        L"Mostrar duplicados (presentes en ambos lados)",
        L"Mostrar archivos \u00FAnicos (presentes solo en un lado)",
        L"Incluir subcarpetas (escaneo recursivo)",
        L"Modo asim\u00E9trico (Espejo: elimina hu\u00E9rfanos a la derecha)",
        L"Sincronizar archivos visibles filtrados",
        L"Pausar sincronizaci\u00F3n",
        L"Reanudar sincronizaci\u00F3n",
        L"Cancelar operaci\u00F3n actual",
        L"Intercambiar carpetas Izquierda y Derecha",
        L"Explorar carpeta Izquierda",
        L"Explorar carpeta Derecha"
    },
    // DE - Deutsch
    {
        L"de",
        L"Ordner-Synchronisierung",
        L"Vergleichen (F5)",
        L"Unterordner",
        L"Asymmetrisch",
        L"Synchronisieren",
        L"Erweiterungen:",
        L"Alle",
        L"Ohne Erw.",
        L"Name (L)", L"Gr\u00F6\u00DFe (L)", L"Datum (L)", L"Aktion", L"Datum (R)", L"Gr\u00F6\u00DFe (R)", L"Name (R)",
        L"Ignorieren",
        L"Bereit - Pfad eingeben (Tab), hineinziehen oder Ordner w\u00E4hlen und Vergleichen (F5)",
        L"Scannen... %.1fs | %zu Dateien (%zu Ordner)",
        L"Scan wird abgebrochen...",
        L"Scan abgebrochen.",
        L"Synchronisierung l\u00E4uft...",
        L"Synchronisierung wird abgebrochen...",
        L"Bereit - %zu Dateien in %llu ms (Gleich: %zu, Ungl.: %zu, Nur L: %zu, Nur R: %zu) | Sichtbar: %zu | %zu gew.",
        L" [Neuer Ordner wird beim Sync erstellt]",
        L"Sync: %d / %d (%s / %s) | %s | Verbl.: %s",
        L"Bitte geben Sie vor dem Vergleich beide Ordnerpfade (Links und Rechts) an.",
        L"Die beiden gew\u00E4hlten Ordner sind identisch. Bitte w\u00E4hlen Sie zwei verschiedene Ordner.",
        L"Keine sichtbaren Dateien mit aktiver Aktion (->, <-, X) zum Synchronisieren.",
        L"Synchronisierung best\u00E4tigen",
        L"Die %zu aktuell sichtbaren und gefilterten Dateien synchronisieren?\n\n  -> Kopieren Links -> Rechts: %zu\n  <- Kopieren Rechts -> Links: %zu\n  X  Rechts l\u00F6schen (Spiegeln): %zu",
        L"TwinDisk - Scanfehler",
        L"Unbekannter Fehler beim Scannen.",
        L"TwinDisk - Hinweise",
        L"Synchronisierung mit %zu Fehlern abgeschlossen:\n\n",
        L"Synchronisierung l\u00E4uft. Abbrechen und schlie\u00DFen?",
        L"Ordner nicht gefunden oder nicht erreichbar: ",
        L"Scanfehler (%lu): %s",
        L"Auflistungsfehler (%lu): %s",
        L"Vorgang abgebrochen: ",
        L"Kopierfehler (%lu): %s",
        L"Gr\u00F6\u00DFenpr\u00FCfung fehlgeschlagen (%llu vs %llu Bytes): %s",
        L"Ordner nicht erstellbar (%lu): %s",
        L"L\u00F6schfehler (%lu): %s",
        L"Ordner ausw\u00E4hlen",
        L"\u21B5",
        L"\u2191",
        L"Name / Laufwerk",
        L"\u00C4nderungsdatum",
        L"Typ",
        L"Lokaler Datentr\u00E4ger",
        L"Netzlaufwerk (SMB)",
        L"Wechseldatentr\u00E4ger",
        L"Optisches Laufwerk",
        L"RAM-Laufwerk",
        L"Laufwerk",
        L"Ordner",
        L"Ausgew\u00E4hlter Ordner: ",
        L"(Laufwerk w\u00E4hlen)",
        L"Ordner w\u00E4hlen",
        L"Abbrechen",
        L"Bitte w\u00E4hlen Sie einen g\u00FCltigen Ordner.",
        L"Pausiert: %d / %d (%s / %s) - Zum Fortsetzen klicken",
        L"%d%% \u2022 PAUSE",
        L"Linken und rechten Ordner vergleichen (F5)",
        L"Nach rechts zu kopierende Dateien anzeigen (L \u2192 R)",
        L"Nach links zu kopierende Dateien anzeigen (R \u2192 L)",
        L"Unterschiedliche Dateien anzeigen (\u2260)",
        L"Identische Dateien anzeigen (=)",
        L"Duplikate anzeigen (auf beiden Seiten vorhanden)",
        L"Einzelne Dateien anzeigen (nur auf einer Seite)",
        L"Unterordner einbeziehen (rekursiv)",
        L"Asymmetrischer Modus (Spiegeln: verwaiste rechts l\u00F6schen)",
        L"Sichtbare gefilterte Dateien synchronisieren",
        L"Synchronisierung pausieren",
        L"Synchronisierung fortsetzen",
        L"Aktuellen Vorgang abbrechen",
        L"Linken und rechten Ordner tauschen",
        L"Linken Ordner durchsuchen",
        L"Rechten Ordner durchsuchen"
    },
    // SV - Svenska
    {
        L"sv",
        L"Mappsynkronisering",
        L"J\u00E4mf\u00F6r (F5)",
        L"Undermappar",
        L"Asymmetrisk",
        L"Synkronisera",
        L"Fil\u00E4ndelser:",
        L"Alla",
        L"Utan \u00E4nd.",
        L"Namn (V)", L"Storlek (V)", L"Datum (V)", L"\u00C5tg\u00E4rd", L"Datum (H)", L"Storlek (H)", L"Namn (H)",
        L"Ignorera",
        L"Redo - Skriv (Tab kompletterar), sl\u00E4pp eller v\u00E4lj tv\u00E5 mappar och tryck J\u00E4mf\u00F6r (F5)",
        L"Skannar... %.1fs | %zu filer (%zu mappar)",
        L"Avbryter skanning...",
        L"Skanning avbruten.",
        L"Synkroniserar...",
        L"Avbryter synkronisering...",
        L"Redo - %zu filer p\u00E5 %llu ms (Lika: %zu, Olika: %zu, Endast V: %zu, Endast H: %zu) | Synliga: %zu | %zu valda",
        L" [Ny mapp skapas vid synkronisering]",
        L"Synk: %d / %d (%s / %s) | %s | Kvar: %s",
        L"Ange b\u00E5de v\u00E4nster och h\u00F6ger mapps\u00F6kv\u00E4g innan j\u00E4mf\u00F6relse.",
        L"De tv\u00E5 valda mapparna \u00E4r identiska. V\u00E4lj tv\u00E5 olika mappar.",
        L"Inga synliga filer med aktiv \u00E5tg\u00E4rd (->, <-, X) att synkronisera.",
        L"Bekr\u00E4fta synkronisering",
        L"Synkronisera de %zu synliga och filtrerade filerna?\n\n  -> Kopiera V\u00E4nster -> H\u00F6ger: %zu\n  <- Kopiera H\u00F6ger -> V\u00E4nster: %zu\n  X  Ta bort till H\u00F6ger (Spegla): %zu",
        L"TwinDisk - Skanningsfel",
        L"Ok\u00E4nt fel vid skanning.",
        L"TwinDisk - Synkroniseringsvarningar",
        L"Synkronisering slutf\u00F6rd med %zu fel:\n\n",
        L"Synkronisering p\u00E5g\u00E5r. Avbryta och st\u00E4nga?",
        L"Mappen hittades inte eller \u00E4r otillg\u00E4nglig: ",
        L"Skanningsfel (%lu): %s",
        L"Uppr\u00E4kningsfel (%lu): %s",
        L"\u00C5tg\u00E4rden avbr\u00F6ts: ",
        L"Kopieringsfel (%lu): %s",
        L"Storlekskontroll misslyckades (%llu mot %llu byte): %s",
        L"Kan inte skapa mapp (%lu): %s",
        L"Borttagningsfel (%lu): %s",
        L"V\u00E4lj mapp",
        L"\u21B5",
        L"\u2191",
        L"Namn / Enhet",
        L"\u00C4ndrad",
        L"Typ",
        L"Lokal disk",
        L"N\u00E4tverksenhet (SMB)",
        L"Flyttbar enhet",
        L"Optisk enhet",
        L"RAM-disk",
        L"Enhet",
        L"Mapp",
        L"Vald mapp: ",
        L"(v\u00E4lj en enhet)",
        L"V\u00E4lj mapp",
        L"Avbryt",
        L"V\u00E4lj en giltig mapp.",
        L"Pausad: %d / %d (%s / %s) - Klicka Forts\u00E4tt f\u00F6r att \u00E5teruppta",
        L"%d%% \u2022 PAUS",
        L"J\u00E4mf\u00F6r v\u00E4nster och h\u00F6ger mapp (F5)",
        L"Visa filer att kopiera till h\u00F6ger (V \u2192 H)",
        L"Visa filer att kopiera till v\u00E4nster (H \u2192 V)",
        L"Visa olika filer (\u2260)",
        L"Visa identiska filer (=)",
        L"Visa dubbletter (finns p\u00E5 b\u00E5da sidor)",
        L"Visa ensamma filer (finns bara p\u00E5 en sida)",
        L"Inkludera undermappar (rekursiv skanning)",
        L"Asymmetriskt l\u00E4ge (Spegla: ta bort p\u00E5 h\u00F6ger sida)",
        L"Synkronisera synliga filtrerade filer",
        L"Pausa synkronisering",
        L"Forts\u00E4tt synkronisering",
        L"Avbryt p\u00E5g\u00E5ende \u00E5tg\u00E4rd",
        L"Byt plats p\u00E5 v\u00E4nster och h\u00F6ger mapp",
        L"Bl\u00E4ddra i v\u00E4nster mapp",
        L"Bl\u00E4ddra i h\u00F6ger mapp"
    }
}};

// -----------------------------------------------------------------------------
// RAII Handle & Utility Helpers
// -----------------------------------------------------------------------------
struct ScopedHandle {
    HANDLE handle = INVALID_HANDLE_VALUE;
    ScopedHandle() = default;
    explicit ScopedHandle(HANDLE h) : handle(h) {}
    ~ScopedHandle() {
        if (handle != INVALID_HANDLE_VALUE && handle != nullptr) {
            CloseHandle(handle);
        }
    }
    ScopedHandle(const ScopedHandle&) = delete;
    ScopedHandle& operator=(const ScopedHandle&) = delete;
    ScopedHandle(ScopedHandle&& other) noexcept : handle(other.handle) {
        other.handle = INVALID_HANDLE_VALUE;
    }
    ScopedHandle& operator=(ScopedHandle&& other) noexcept {
        if (this != &other) {
            if (handle != INVALID_HANDLE_VALUE && handle != nullptr) {
                CloseHandle(handle);
            }
            handle = other.handle;
            other.handle = INVALID_HANDLE_VALUE;
        }
        return *this;
    }
    bool valid() const { return handle != INVALID_HANDLE_VALUE && handle != nullptr; }
};

struct ScopedFindHandle {
    HANDLE handle = INVALID_HANDLE_VALUE;
    explicit ScopedFindHandle(HANDLE h = INVALID_HANDLE_VALUE) : handle(h) {}
    ~ScopedFindHandle() {
        if (handle != INVALID_HANDLE_VALUE) {
            FindClose(handle);
        }
    }
    ScopedFindHandle(const ScopedFindHandle&) = delete;
    ScopedFindHandle& operator=(const ScopedFindHandle&) = delete;
};

inline uint64_t FileTimeToUInt64(const FILETIME& ft) {
    return (static_cast<uint64_t>(ft.dwHighDateTime) << 32) | static_cast<uint64_t>(ft.dwLowDateTime);
}

inline int CompareOrdinalCI(const std::wstring& a, const std::wstring& b) {
    const int res = CompareStringOrdinal(a.c_str(), -1, b.c_str(), -1, TRUE);
    if (res == CSTR_LESS_THAN) return -1;
    if (res == CSTR_GREATER_THAN) return 1;
    return 0;
}

inline bool StartsWithOrdinalCI(const std::wstring& text, const std::wstring& prefix) {
    if (prefix.empty()) return true;
    if (text.size() < prefix.size()) return false;
    return CompareStringOrdinal(text.c_str(), static_cast<int>(prefix.size()),
                                prefix.c_str(), static_cast<int>(prefix.size()), TRUE) == CSTR_EQUAL;
}

std::wstring TrimPath(std::wstring p) {
    auto isTrimChar = [](wchar_t ch) {
        return ch == L' ' || ch == L'\t' || ch == L'\r' || ch == L'\n' || ch == L'"';
    };
    while (!p.empty() && isTrimChar(p.front())) p.erase(p.begin());
    while (!p.empty() && isTrimChar(p.back())) p.pop_back();
    for (wchar_t& ch : p) {
        if (ch == L'/') ch = L'\\';
    }
    if (p.size() > 2) {
        std::wstring clean;
        clean.reserve(p.size());
        size_t i = 0;
        if (p[0] == L'\\' && p[1] == L'\\') {
            clean += L"\\\\";
            i = 2;
        }
        bool prevSlash = false;
        for (; i < p.size(); ++i) {
            if (p[i] == L'\\') {
                if (!prevSlash) clean.push_back(L'\\');
                prevSlash = true;
            } else {
                clean.push_back(p[i]);
                prevSlash = false;
            }
        }
        p = std::move(clean);
    }
    while (p.size() > 3 && p.back() == L'\\') {
        p.pop_back();
    }
    if (p.size() == 2 && std::iswalpha(p[0]) && p[1] == L':') {
        p.push_back(L'\\');
    }
    return p;
}

std::wstring MakeSearchMask(const std::wstring& dir) {
    if (dir.empty()) return L"";
    if (dir.back() == L'\\') return dir + L"*";
    return dir + L"\\*";
}

std::wstring JoinPath(const std::wstring& dir, const std::wstring& file) {
    if (dir.empty()) return file;
    if (dir.back() == L'\\') return dir + file;
    return dir + L"\\" + file;
}

std::wstring ToWin32LongPath(const std::wstring& path) {
    if (path.empty()) return path;
    if (path.size() >= 4 && path[0] == L'\\' && path[1] == L'\\' && path[2] == L'?' && path[3] == L'\\') {
        return path;
    }
    if (path.size() >= 2 && path[0] == L'\\' && path[1] == L'\\' && path[2] != L'?') {
        return L"\\\\?\\UNC\\" + path.substr(2);
    }
    if (path.size() >= 2 && std::iswalpha(path[0]) && path[1] == L':') {
        std::wstring root = path.substr(0, 2) + L"\\";
        const UINT drvType = GetDriveTypeW(root.c_str());
        if (drvType == DRIVE_REMOTE) {
            if (path.size() >= 235) {
                wchar_t uncBuf[MAX_PATH * 2]{};
                DWORD uncSize = static_cast<DWORD>(_countof(uncBuf));
                wchar_t drv[3] = { path[0], L':', L'\0' };
                if (WNetGetConnectionW(drv, uncBuf, &uncSize) == NO_ERROR && uncBuf[0] == L'\\' && uncBuf[1] == L'\\') {
                    std::wstring fullUnc = uncBuf;
                    if (path.size() > 2) {
                        if (path[2] != L'\\' && fullUnc.back() != L'\\') fullUnc.push_back(L'\\');
                        fullUnc += path.substr((path[2] == L'\\') ? 3 : 2);
                    }
                    return L"\\\\?\\UNC\\" + fullUnc.substr(2);
                }
            }
            return path;
        }
        return L"\\\\?\\" + path;
    }
    return path;
}

bool DirectoryExistsWin32(const std::wstring& path) {
    if (path.empty()) return false;
    DWORD attrs = GetFileAttributesW(path.c_str());
    if (attrs != INVALID_FILE_ATTRIBUTES) {
        return (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0;
    }
    if (path.size() >= 240 || (path.size() >= 2 && path[0] == L'\\' && path[1] == L'\\')) {
        const std::wstring lp = ToWin32LongPath(path);
        if (lp != path) {
            attrs = GetFileAttributesW(lp.c_str());
            if (attrs != INVALID_FILE_ATTRIBUTES) {
                return (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0;
            }
        }
    }
    return false;
}

bool HasReachableRoot(const std::wstring& path) {
    if (path.size() >= 2 && std::iswalpha(path[0]) && path[1] == L':') {
        std::wstring root(1, path[0]);
        root += L":\\";
        return DirectoryExistsWin32(root);
    }
    if (path.size() > 2 && path[0] == L'\\' && path[1] == L'\\') {
        const size_t s1 = path.find(L'\\', 2);
        if (s1 == std::wstring::npos) return false;
        const size_t s2 = path.find(L'\\', s1 + 1);
        const std::wstring shareRoot = (s2 == std::wstring::npos) ? path : path.substr(0, s2);
        return DirectoryExistsWin32(shareRoot);
    }
    return false;
}

bool CreateDirectoryTreeWin32(const std::wstring& dir, DWORD& outErr) {
    outErr = 0;
    if (dir.empty()) {
        outErr = ERROR_INVALID_NAME;
        return false;
    }
    if (DirectoryExistsWin32(dir)) return true;

    std::wstring clean = TrimPath(dir);
    size_t startIdx = 0;
    if (clean.size() >= 3 && std::iswalpha(clean[0]) && clean[1] == L':' && clean[2] == L'\\') {
        startIdx = 3;
    } else if (clean.size() > 2 && clean[0] == L'\\' && clean[1] == L'\\') {
        const size_t s1 = clean.find(L'\\', 2);
        const size_t s2 = (s1 == std::wstring::npos) ? std::wstring::npos : clean.find(L'\\', s1 + 1);
        if (s2 == std::wstring::npos) {
            outErr = ERROR_BAD_NETPATH;
            return false;
        }
        startIdx = s2 + 1;
    }

    for (size_t pos = startIdx; pos <= clean.size(); ++pos) {
        if (pos == clean.size() || clean[pos] == L'\\') {
            const std::wstring sub = clean.substr(0, pos);
            if (!sub.empty() && !DirectoryExistsWin32(sub)) {
                const std::wstring subLong = ToWin32LongPath(sub);
                if (!CreateDirectoryW(subLong.c_str(), nullptr)) {
                    const DWORD err = GetLastError();
                    if (err != ERROR_ALREADY_EXISTS || !DirectoryExistsWin32(sub)) {
                        outErr = err;
                        return false;
                    }
                }
            }
        }
    }
    return DirectoryExistsWin32(clean);
}

bool IsAllAsciiDigits(std::wstring_view s) {
    if (s.empty()) return false;
    for (wchar_t ch : s) {
        if (ch < L'0' || ch > L'9') return false;
    }
    return true;
}

std::wstring ExtractExtensionLower(const std::wstring& filename) {
    size_t end = filename.size();
    while (end > 0) {
        const size_t dot = filename.rfind(L'.', end - 1);
        if (dot == std::wstring::npos || dot == 0 || dot >= end - 1) {
            return L"";
        }
        const std::wstring_view token(filename.data() + dot + 1, end - (dot + 1));
        if (IsAllAsciiDigits(token)) {
            // Exclude numeric PTC Creo version extensions (.1, .22, .697, ...)
            end = dot;
            continue;
        }
        std::wstring ext;
        ext.reserve(token.size() + 1);
        ext.push_back(L'.');
        for (wchar_t ch : token) {
            ext.push_back(static_cast<wchar_t>(std::towlower(ch)));
        }
        return ext;
    }
    return L"";
}

std::wstring FormatSizeSpaced(uint64_t size) {
    wchar_t buf[32]{};
    swprintf_s(buf, L"%llu", static_cast<unsigned long long>(size));
    std::wstring raw(buf);
    std::wstring out;
    out.reserve(raw.size() + raw.size() / 3);
    int count = 0;
    for (size_t i = raw.size(); i > 0; --i) {
        if (count > 0 && (count % 3) == 0) {
            out.push_back(L' ');
        }
        out.push_back(raw[i - 1]);
        ++count;
    }
    std::reverse(out.begin(), out.end());
    return out;
}

std::wstring FormatFileTimeLocal(const FILETIME& ftUtc) {
    FILETIME ftLocal{};
    SYSTEMTIME st{};
    if (!FileTimeToLocalFileTime(&ftUtc, &ftLocal) || !FileTimeToSystemTime(&ftLocal, &st)) {
        return L"";
    }
    wchar_t buf[32]{};
    swprintf_s(buf, L"%02u/%02u/%04u %02u:%02u:%02u",
               st.wDay, st.wMonth, st.wYear,
               st.wHour, st.wMinute, st.wSecond);
    return buf;
}

std::wstring FormatBytesCompact(uint64_t bytes) {
    wchar_t buf[48]{};
    const double kb = static_cast<double>(bytes) / 1024.0;
    const double mb = kb / 1024.0;
    const double gb = mb / 1024.0;
    if (gb >= 1.0) {
        swprintf_s(buf, L"%.2f GB", gb);
    } else if (mb >= 1.0) {
        swprintf_s(buf, L"%.1f MB", mb);
    } else if (kb >= 1.0) {
        swprintf_s(buf, L"%.0f KB", kb);
    } else {
        swprintf_s(buf, L"%llu B", static_cast<unsigned long long>(bytes));
    }
    return buf;
}

std::wstring FormatRateCompact(double bytesPerSec) {
    if (bytesPerSec <= 1.0) return L"-- MB/s";
    wchar_t buf[48]{};
    const double mbps = bytesPerSec / (1024.0 * 1024.0);
    if (mbps >= 1.0) {
        swprintf_s(buf, L"%.1f MB/s", mbps);
    } else {
        swprintf_s(buf, L"%.0f KB/s", bytesPerSec / 1024.0);
    }
    return buf;
}

std::wstring FormatDurationCompact(uint64_t totalSeconds) {
    wchar_t buf[32]{};
    if (totalSeconds < 60) {
        swprintf_s(buf, L"~%llus", static_cast<unsigned long long>(totalSeconds));
    } else if (totalSeconds < 3600) {
        const uint64_t m = totalSeconds / 60;
        const uint64_t s = totalSeconds % 60;
        swprintf_s(buf, L"~%llum %02llus", static_cast<unsigned long long>(m), static_cast<unsigned long long>(s));
    } else {
        const uint64_t h = totalSeconds / 3600;
        const uint64_t m = (totalSeconds % 3600) / 60;
        swprintf_s(buf, L"~%lluh %02llum", static_cast<unsigned long long>(h), static_cast<unsigned long long>(m));
    }
    return buf;
}

std::wstring ComputeLongestCommonPrefixCI(const std::vector<std::wstring>& items) {
    if (items.empty()) return L"";
    std::wstring lcp = items[0];
    for (size_t i = 1; i < items.size(); ++i) {
        const std::wstring& s = items[i];
        size_t len = std::min(lcp.size(), s.size());
        size_t match = 0;
        while (match < len) {
            if (std::towlower(lcp[match]) != std::towlower(s[match])) {
                break;
            }
            ++match;
        }
        lcp.resize(match);
        if (lcp.empty()) break;
    }
    return lcp;
}

// -----------------------------------------------------------------------------
// Data Structures for Scanning, Comparing & Syncing
// -----------------------------------------------------------------------------
struct FileEntry {
    std::wstring name;
    std::wstring ext;
    uint64_t     size = 0;
    bool         isReadOnly = false;
    FILETIME     ftCreate{};
    FILETIME     ftAccess{};
    FILETIME     ftWrite{};
};

enum class CompareState {
    LeftToRight,
    RightToLeft,
    Conflict,
    Identical
};

enum class SyncAction {
    CopyL2R,
    CopyR2L,
    Conflict,
    Equal,
    DeleteRight,
    Ignore
};

struct CompareItem {
    std::wstring displayName;
    std::wstring leftName;
    std::wstring rightName;
    std::wstring ext;
    bool         hasLeft  = false;
    bool         hasRight = false;
    bool         leftReadOnly  = false;
    bool         rightReadOnly = false;
    uint64_t     leftSize  = 0;
    uint64_t     rightSize = 0;
    FILETIME     leftCreate{};
    FILETIME     leftAccess{};
    FILETIME     leftWrite{};
    FILETIME     rightCreate{};
    FILETIME     rightAccess{};
    FILETIME     rightWrite{};

    CompareState state = CompareState::Identical;
    SyncAction   action = SyncAction::Equal;
    bool         manualOverride = false;

    std::wstring leftSizeStr;
    std::wstring rightSizeStr;
    std::wstring leftDateStr;
    std::wstring rightDateStr;

    bool isSingle() const { return !(hasLeft && hasRight); }
};

struct ScanResult {
    std::wstring              leftDir;
    std::wstring              rightDir;
    std::vector<CompareItem>  items;
    std::vector<std::wstring> uniqueExts;
    uint64_t                  elapsedMs = 0;
    bool                      leftMissing = false;
    bool                      rightMissing = false;
    bool                      cancelled = false;
    bool                      success = false;
    std::wstring              errorMessage;
};

struct ExtButton {
    HWND         hwnd = nullptr;
    int          id = 0;
    std::wstring extKey;
    std::wstring label;
    int          width = 56;
    bool         checked = false;
};

struct SyncTask {
    SyncAction   action = SyncAction::Ignore;
    std::wstring srcPath;
    std::wstring dstPath;
    uint64_t     size = 0;
    bool         dstExists = false;
    bool         dstReadOnly = false;
    FILETIME     ftCreate{};
    FILETIME     ftAccess{};
    FILETIME     ftWrite{};
};

struct SyncSummary {
    size_t successCount = 0;
    size_t errorCount = 0;
    bool   cancelled = false;
    std::vector<std::wstring> errors;
};

struct AutoCompleteResult {
    HWND                      targetEdit = nullptr;
    uint64_t                  generation = 0;
    bool                      tabTriggered = false;
    std::vector<std::wstring> suggestions;
};

// -----------------------------------------------------------------------------
// Global Application State
// -----------------------------------------------------------------------------
struct AppState {
    HINSTANCE hInst = nullptr;
    HWND      hMain = nullptr;
    HFONT     hFont = nullptr;
    HFONT     hFontBold = nullptr;
    HICON     hIconBig = nullptr;
    HICON     hIconSmall = nullptr;
    HBRUSH    hBrushDarkBg = nullptr;
    HBRUSH    hBrushDarkEdit = nullptr;
    HBRUSH    hBrushDarkRowAlt = nullptr;
    HBRUSH    hBrushLightBg = nullptr;
    HBRUSH    hBrushLightEdit = nullptr;
    int       dpi = 96;
    Lang      lang = Lang::EN;
    bool      darkMode = false;

    // Row 1 Controls
    HWND hEditLeft = nullptr;
    HWND hBtnBrowseLeft = nullptr;
    HWND hBtnSwap = nullptr;
    HWND hEditRight = nullptr;
    HWND hBtnBrowseRight = nullptr;
    RECT rcEditLeftBox{};
    RECT rcEditRightBox{};

    // Row 2 Controls (Single-row GNOME-style icon toolbar)
    HWND hBtnCompare = nullptr;
    HWND hChkSubdirs = nullptr;
    HWND hChkAsymmetric = nullptr;
    HWND hBtnShowL2R = nullptr;
    HWND hBtnShowEq = nullptr;
    HWND hBtnShowDiff = nullptr;
    HWND hBtnShowR2L = nullptr;
    HWND hBtnShowDups = nullptr;
    HWND hBtnShowSingles = nullptr;
    HWND hBtnSync = nullptr;
    HWND hBtnPause = nullptr;
    HWND hBtnCancel = nullptr;
    HWND hToolTip = nullptr;
    HWND hTipTarget = nullptr;
    HWND hTipPending = nullptr;
    std::wstring tipCurrentText;
    std::unordered_map<HWND, std::wstring> tipTexts;
    std::array<int, 5> toolbarDividerX{};
    int toolbarDividerTop = 0;
    int toolbarDividerBottom = 0;

    // Filter / Toggle States (owner-drawn)
    bool optSubdirs = false;
    bool optAsymmetric = false;
    bool showL2R = true;
    bool showEq = false;
    bool showDiff = true;
    bool showR2L = true;
    bool showDups = true;
    bool showSingles = true;
    bool extAll = true;

    // Row 3 Dynamic Extension Bar
    HWND                   hLblExt = nullptr;
    HWND                   hBtnExtAll = nullptr;
    std::vector<ExtButton> extButtons;

    // Center Table & Bottom Bar
    HWND hListView = nullptr;
    HWND hProgress = nullptr;
    HWND hStatusLabel = nullptr;

    // Pure-Win32 Path Autocomplete Popup
    HWND                      hAcPopup = nullptr;
    HWND                      hAcTargetEdit = nullptr;
    std::vector<std::wstring> acItems;
    std::atomic<uint64_t>     acGen{0};
    bool                      acSuppressChange = false;

    // Data
    std::wstring             currentLeftDir;
    std::wstring             currentRightDir;
    bool                     currentLeftMissing = false;
    bool                     currentRightMissing = false;
    std::vector<CompareItem> allItems;
    std::vector<size_t>      filteredIndices;
    uint64_t                 lastScanMs = 0;

    // Sorting & Picker Sorting
    int  sortCol = 0;
    bool sortAsc = true;
    int  pickerSortCol = 0;
    bool pickerSortAsc = true;

    // Background operations & live progress/ETA
    std::atomic<bool>     isScanning{false};
    std::atomic<bool>     cancelScan{false};
    std::atomic<size_t>   scanFilesCount{0};
    std::atomic<size_t>   scanDirsCount{0};
    ULONGLONG             scanStartTick = 0;
    bool                  scanMarqueeActive = false;
    int                   scanMarqueePos = 0;

    std::atomic<bool>       isClosing{false};
    std::atomic<bool>       isSyncing{false};
    std::atomic<bool>       isPaused{false};
    std::atomic<bool>       cancelSync{false};
    std::mutex              syncPauseMutex;
    std::condition_variable syncPauseCv;
    ULONGLONG               syncPauseStartTick = 0;
    std::atomic<uint64_t>   syncTotalBytes{0};
    std::atomic<uint64_t>   syncBytesDone{0};
    std::atomic<size_t>     syncFilesDone{0};
    size_t                  syncFilesTotal = 0;
    ULONGLONG               syncStartTick = 0;
    ULONGLONG               syncLastTick = 0;
    uint64_t                syncLastBytes = 0;
    double                  syncSmoothedBps = 0.0;
    double                  syncSmoothedEtaSec = -1.0;
    ULONGLONG               syncLastEtaTick = 0;
    std::wstring            syncCachedEtaStr;
    std::wstring            progressOverlayText;

    std::thread             workerThread;
    std::mutex              syncSummaryMutex;
    SyncSummary             lastSyncSummary;
};

AppState g_app;

inline const LangStrings& Tr() {
    return kLangTable[static_cast<size_t>(g_app.lang)];
}

int ScaleDpi(int px) {
    return MulDiv(px, g_app.dpi, 96);
}

std::wstring GetWindowTextStr(HWND hwnd) {
    const int len = GetWindowTextLengthW(hwnd);
    if (len <= 0) return L"";
    std::wstring s(static_cast<size_t>(len) + 1, L'\0');
    GetWindowTextW(hwnd, s.data(), len + 1);
    s.resize(static_cast<size_t>(len));
    return s;
}

Lang DetectSystemLanguage() {
    const LANGID uiLang = GetUserDefaultUILanguage();
    switch (PRIMARYLANGID(uiLang)) {
    case LANG_FRENCH:  return Lang::FR;
    case LANG_ITALIAN: return Lang::IT;
    case LANG_SPANISH: return Lang::ES;
    case LANG_GERMAN:  return Lang::DE;
    case LANG_SWEDISH: return Lang::SV;
    default:           return Lang::EN;
    }
}

bool TryParseLangCode(const std::wstring& raw, Lang& outLang) {
    std::wstring lower;
    lower.reserve(raw.size());
    for (wchar_t ch : raw) {
        if (ch == L'-' || ch == L'_') break;
        lower.push_back(static_cast<wchar_t>(std::towlower(ch)));
    }
    for (size_t i = 0; i < static_cast<size_t>(Lang::COUNT); ++i) {
        if (lower == kLangTable[i].code) {
            outLang = static_cast<Lang>(i);
            return true;
        }
    }
    return false;
}

std::wstring ReadRegistryString(HKEY hKey, const wchar_t* valueName) {
    wchar_t buf[1024]{};
    DWORD bytes = sizeof(buf);
    DWORD type = 0;
    if (RegQueryValueExW(hKey, valueName, nullptr, &type, reinterpret_cast<LPBYTE>(buf), &bytes) == ERROR_SUCCESS &&
        type == REG_SZ)
    {
        return buf;
    }
    return L"";
}

void LoadUserPreferences(std::wstring& outLeft, std::wstring& outRight) {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, REG_SUBKEY, 0, KEY_READ, &hKey) == ERROR_SUCCESS) {
        outLeft = TrimPath(ReadRegistryString(hKey, REG_VAL_LEFT_DIR));
        outRight = TrimPath(ReadRegistryString(hKey, REG_VAL_RIGHT_DIR));

        DWORD val = 0;
        DWORD sz = sizeof(val);
        DWORD type = 0;
        if (RegQueryValueExW(hKey, REG_VAL_PK_SCOL, nullptr, &type, reinterpret_cast<LPBYTE>(&val), &sz) == ERROR_SUCCESS &&
            type == REG_DWORD && val <= 2)
        {
            g_app.pickerSortCol = static_cast<int>(val);
        }
        sz = sizeof(val);
        if (RegQueryValueExW(hKey, REG_VAL_PK_SASC, nullptr, &type, reinterpret_cast<LPBYTE>(&val), &sz) == ERROR_SUCCESS &&
            type == REG_DWORD)
        {
            g_app.pickerSortAsc = (val != 0);
        }
        RegCloseKey(hKey);
    }
}

void SaveUserPreferences() {
    HKEY hKey = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, REG_SUBKEY, 0, nullptr, 0, KEY_WRITE, nullptr, &hKey, nullptr) == ERROR_SUCCESS) {
        const std::wstring left = TrimPath(GetWindowTextStr(g_app.hEditLeft));
        const std::wstring right = TrimPath(GetWindowTextStr(g_app.hEditRight));
        RegSetValueExW(hKey, REG_VAL_LEFT_DIR, 0, REG_SZ,
                       reinterpret_cast<const BYTE*>(left.c_str()),
                       static_cast<DWORD>((left.size() + 1) * sizeof(wchar_t)));
        RegSetValueExW(hKey, REG_VAL_RIGHT_DIR, 0, REG_SZ,
                       reinterpret_cast<const BYTE*>(right.c_str()),
                       static_cast<DWORD>((right.size() + 1) * sizeof(wchar_t)));
        const DWORD pkCol = static_cast<DWORD>(g_app.pickerSortCol);
        const DWORD pkAsc = g_app.pickerSortAsc ? 1u : 0u;
        RegSetValueExW(hKey, REG_VAL_PK_SCOL, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&pkCol), sizeof(pkCol));
        RegSetValueExW(hKey, REG_VAL_PK_SASC, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&pkAsc), sizeof(pkAsc));
        RegCloseKey(hKey);
    }
}

// -----------------------------------------------------------------------------
// Windows 10/11 Fluent Dark & Light Theme Engine
// -----------------------------------------------------------------------------
constexpr COLORREF DARK_BG_COLOR       = RGB(32, 35, 42);    // #20232A (subtle Nord-tinted charcoal)
constexpr COLORREF DARK_SURFACE_COLOR  = RGB(42, 46, 56);    // #2A2E38
constexpr COLORREF DARK_ROW_ALT_COLOR  = RGB(37, 41, 49);    // #252931
constexpr COLORREF DARK_EDIT_COLOR     = RGB(46, 51, 62);    // #2E333E
constexpr COLORREF DARK_HEADER_COLOR   = RGB(42, 47, 57);    // #2A2F39
constexpr COLORREF DARK_BTN_COLOR      = RGB(48, 53, 64);    // #303540
constexpr COLORREF DARK_BTN_HOVER      = RGB(61, 68, 82);    // #3D4452
constexpr COLORREF DARK_BTN_ACTIVE     = RGB(49, 64, 84);    // #314054
constexpr COLORREF DARK_BORDER_COLOR   = RGB(67, 74, 89);    // #434A59
constexpr COLORREF DARK_FOCUS_BORDER   = RGB(136, 172, 208); // #88ACD0 (Nord Frost)
constexpr COLORREF DARK_TEXT_COLOR     = RGB(236, 239, 244); // #ECEFF4 (Nord Snow Storm)
constexpr COLORREF DARK_MUTED_TEXT     = RGB(154, 162, 177); // #9AA2B1
constexpr COLORREF DARK_SEL_COLOR      = RGB(59, 77, 101);   // #3B4D65

constexpr COLORREF LIGHT_BG_COLOR      = RGB(242, 244, 248); // #F2F4F8 (Nord Light)
constexpr COLORREF LIGHT_SURFACE_COLOR = RGB(255, 255, 255);
constexpr COLORREF LIGHT_ROW_ALT_COLOR = RGB(246, 248, 251);
constexpr COLORREF LIGHT_EDIT_COLOR    = RGB(255, 255, 255);
constexpr COLORREF LIGHT_HEADER_COLOR  = RGB(234, 238, 244);
constexpr COLORREF LIGHT_BTN_COLOR     = RGB(255, 255, 255);
constexpr COLORREF LIGHT_BTN_HOVER     = RGB(236, 241, 247);
constexpr COLORREF LIGHT_BTN_ACTIVE    = RGB(222, 232, 244);
constexpr COLORREF LIGHT_BORDER_COLOR  = RGB(203, 210, 222);
constexpr COLORREF LIGHT_FOCUS_BORDER  = RGB(76, 106, 142);  // #4C6A8E
constexpr COLORREF LIGHT_TEXT_COLOR    = RGB(46, 52, 64);    // #2E3440 (Nord Polar Night)
constexpr COLORREF LIGHT_MUTED_TEXT    = RGB(106, 114, 128);
constexpr COLORREF LIGHT_SEL_COLOR     = RGB(212, 224, 238);

// Nord / Nordic muted accent palette
constexpr COLORREF ACCENT_BLUE         = RGB(76, 106, 142);  // #4C6A8E (Nord slate blue)
constexpr COLORREF ACCENT_BLUE_HOVER   = RGB(94, 129, 172);  // #5E81AC (Nord10 Frost)
constexpr COLORREF ACCENT_BLUE_PRESS   = RGB(63, 89, 121);   // #3F5979
constexpr COLORREF ACCENT_BLUE_BORDER  = RGB(129, 161, 193); // #81A1C1 (Nord9 Frost)
constexpr COLORREF ACCENT_GREEN        = RGB(92, 134, 94);   // #5C865E (Nord Aurora sage)
constexpr COLORREF ACCENT_GREEN_HOVER  = RGB(112, 156, 114); // #709C72
constexpr COLORREF ACCENT_GREEN_PRESS  = RGB(74, 110, 76);   // #4A6E4C
constexpr COLORREF ACCENT_GREEN_BORDER = RGB(143, 180, 140); // #8FB48C
constexpr COLORREF ACCENT_AMBER        = RGB(188, 125, 72);  // #BC7D48 (Nord Aurora amber)
constexpr COLORREF ACCENT_AMBER_HOVER  = RGB(208, 145, 90);  // #D0915A
constexpr COLORREF ACCENT_AMBER_PRESS  = RGB(156, 100, 54);  // #9C6436
constexpr COLORREF ACCENT_RED          = RGB(176, 82, 92);   // #B0525C (Nord Aurora red)
constexpr COLORREF ACCENT_RED_HOVER    = RGB(196, 100, 110); // #C4646E
constexpr COLORREF ACCENT_RED_PRESS    = RGB(146, 65, 74);   // #92414A

inline Gdiplus::Color ToGdipColor(COLORREF c, BYTE alpha = 255) {
    return Gdiplus::Color(alpha, GetRValue(c), GetGValue(c), GetBValue(c));
}

inline void AddRoundRectPath(Gdiplus::GraphicsPath& path, float x, float y, float w, float h, float r) {
    const float maxR = std::min(w, h) * 0.5f;
    if (r > maxR) r = maxR;
    if (r <= 0.1f) {
        path.AddRectangle(Gdiplus::RectF(x, y, w, h));
        return;
    }
    const float d = r * 2.0f;
    path.AddArc(x, y, d, d, 180.0f, 90.0f);
    path.AddArc(x + w - d, y, d, d, 270.0f, 90.0f);
    path.AddArc(x + w - d, y + h - d, d, d, 0.0f, 90.0f);
    path.AddArc(x, y + h - d, d, d, 90.0f, 90.0f);
    path.CloseFigure();
}

inline float ScaleDpiF(float px) {
    return px * (static_cast<float>(g_app.dpi) / 96.0f);
}

bool IsWindowsDarkModeEnabled() {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(
            HKEY_CURRENT_USER,
            L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
            0, KEY_READ, &hKey) == ERROR_SUCCESS)
    {
        DWORD val = 1;
        DWORD size = sizeof(val);
        DWORD type = 0;
        const LONG res = RegQueryValueExW(hKey, L"AppsUseLightTheme", nullptr, &type, reinterpret_cast<LPBYTE>(&val), &size);
        RegCloseKey(hKey);
        if (res == ERROR_SUCCESS && type == REG_DWORD) {
            return val == 0;
        }
    }
    return false;
}

void InitUxThemeDarkSupport() {
    HMODULE hUx = LoadLibraryW(L"uxtheme.dll");
    if (!hUx) return;
    using SetPrefModeFn = int(WINAPI*)(int);
    auto setPrefMode = reinterpret_cast<SetPrefModeFn>(
        reinterpret_cast<void*>(GetProcAddress(hUx, MAKEINTRESOURCEA(135))));
    if (setPrefMode) {
        setPrefMode(1);
    }
    using FlushMenusFn = void(WINAPI*)();
    auto flushMenus = reinterpret_cast<FlushMenusFn>(
        reinterpret_cast<void*>(GetProcAddress(hUx, MAKEINTRESOURCEA(136))));
    if (flushMenus) {
        flushMenus();
    }
}

void ApplyDwmDarkTitleBar(HWND hwnd, bool dark) {
    using DwmSetAttrFn = HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
    static DwmSetAttrFn pDwmSetAttr = []() -> DwmSetAttrFn {
        HMODULE hMod = LoadLibraryW(L"dwmapi.dll");
        if (!hMod) return nullptr;
        return reinterpret_cast<DwmSetAttrFn>(reinterpret_cast<void*>(GetProcAddress(hMod, "DwmSetWindowAttribute")));
    }();
    if (!pDwmSetAttr || !hwnd) return;
    const BOOL val = dark ? TRUE : FALSE;
    if (FAILED(pDwmSetAttr(hwnd, 20, &val, sizeof(val)))) {
        pDwmSetAttr(hwnd, 19, &val, sizeof(val));
    }
}

void ApplyUxTheme(HWND hwnd, const wchar_t* subApp, const wchar_t* subId) {
    using SetThemeFn = HRESULT(WINAPI*)(HWND, LPCWSTR, LPCWSTR);
    static SetThemeFn pSetTheme = []() -> SetThemeFn {
        HMODULE hMod = LoadLibraryW(L"uxtheme.dll");
        if (!hMod) return nullptr;
        return reinterpret_cast<SetThemeFn>(reinterpret_cast<void*>(GetProcAddress(hMod, "SetWindowTheme")));
    }();
    if (pSetTheme && hwnd) {
        pSetTheme(hwnd, subApp, subId);
    }
}

void SetControlFlatBorder(HWND hwnd) {
    if (!hwnd) return;
    LONG_PTR exStyle = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
    exStyle &= ~WS_EX_CLIENTEDGE;
    style |= WS_BORDER;
    SetWindowLongPtrW(hwnd, GWL_EXSTYLE, exStyle);
    SetWindowLongPtrW(hwnd, GWL_STYLE, style);
    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
}

void PaintControlBorder(HWND hwnd) {
    if (!hwnd) return;
    HDC hdc = GetWindowDC(hwnd);
    if (!hdc) return;
    RECT rc{};
    GetWindowRect(hwnd, &rc);
    OffsetRect(&rc, -rc.left, -rc.top);
    const bool focused = (GetFocus() == hwnd);
    const COLORREF borderCol = g_app.darkMode
        ? (focused ? DARK_FOCUS_BORDER : DARK_BORDER_COLOR)
        : (focused ? LIGHT_FOCUS_BORDER : LIGHT_BORDER_COLOR);
    HBRUSH br = CreateSolidBrush(borderCol);
    FrameRect(hdc, &rc, br);
    DeleteObject(br);
    ReleaseDC(hwnd, hdc);
}

void ApplyListViewTheme(HWND hLv, bool dark) {
    if (!hLv) return;
    SetControlFlatBorder(hLv);
    ListView_SetExtendedListViewStyleEx(hLv, LVS_EX_GRIDLINES, 0);

    if (dark) {
        ApplyUxTheme(hLv, L"DarkMode_Explorer", nullptr);
        ApplyUxTheme(ListView_GetHeader(hLv), L"DarkMode_ItemsView", nullptr);
        ListView_SetBkColor(hLv, DARK_BG_COLOR);
        ListView_SetTextBkColor(hLv, DARK_BG_COLOR);
        ListView_SetTextColor(hLv, DARK_TEXT_COLOR);
    } else {
        ApplyUxTheme(hLv, L"Explorer", nullptr);
        ApplyUxTheme(ListView_GetHeader(hLv), nullptr, nullptr);
        ListView_SetBkColor(hLv, LIGHT_SURFACE_COLOR);
        ListView_SetTextBkColor(hLv, LIGHT_SURFACE_COLOR);
        ListView_SetTextColor(hLv, LIGHT_TEXT_COLOR);
    }
    InvalidateRect(hLv, nullptr, TRUE);
}

LRESULT HandleHeaderCustomDraw(HWND hHeader, NMLVCUSTOMDRAW* cd, int sortCol = -1, bool sortAsc = true) {
    const bool dark = g_app.darkMode;
    switch (cd->nmcd.dwDrawStage) {
    case CDDS_PREPAINT:
        return CDRF_NOTIFYITEMDRAW;
    case CDDS_ITEMPREPAINT: {
        RECT rc = cd->nmcd.rc;
        const COLORREF hdrBg = dark ? DARK_HEADER_COLOR : LIGHT_HEADER_COLOR;
        const COLORREF hdrBorder = dark ? DARK_BORDER_COLOR : LIGHT_BORDER_COLOR;
        const COLORREF hdrText = dark ? DARK_TEXT_COLOR : LIGHT_TEXT_COLOR;

        HBRUSH bg = CreateSolidBrush(hdrBg);
        FillRect(cd->nmcd.hdc, &rc, bg);
        DeleteObject(bg);

        HPEN sepPen = CreatePen(PS_SOLID, 1, hdrBorder);
        HGDIOBJ oldPen = SelectObject(cd->nmcd.hdc, sepPen);
        MoveToEx(cd->nmcd.hdc, rc.right - 1, rc.top + ScaleDpi(4), nullptr);
        LineTo(cd->nmcd.hdc, rc.right - 1, rc.bottom - ScaleDpi(4));
        MoveToEx(cd->nmcd.hdc, rc.left, rc.bottom - 1, nullptr);
        LineTo(cd->nmcd.hdc, rc.right, rc.bottom - 1);
        SelectObject(cd->nmcd.hdc, oldPen);
        DeleteObject(sepPen);

        wchar_t textBuf[128]{};
        HDITEMW hdi{};
        hdi.mask = HDI_TEXT | HDI_FORMAT;
        hdi.pszText = textBuf;
        hdi.cchTextMax = static_cast<int>(_countof(textBuf));
        SendMessageW(hHeader, HDM_GETITEMW, static_cast<WPARAM>(cd->nmcd.dwItemSpec), reinterpret_cast<LPARAM>(&hdi));

        std::wstring label(textBuf);
        if (static_cast<int>(cd->nmcd.dwItemSpec) == sortCol) {
            label += sortAsc ? L" \u25B2" : L" \u25BC";
        }

        SetBkMode(cd->nmcd.hdc, TRANSPARENT);
        SetTextColor(cd->nmcd.hdc, hdrText);
        HGDIOBJ oldFont = SelectObject(cd->nmcd.hdc, g_app.hFontBold ? g_app.hFontBold : g_app.hFont);

        UINT dtFmt = DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX;
        if ((hdi.fmt & HDF_RIGHT) != 0) dtFmt |= DT_RIGHT;
        else if ((hdi.fmt & HDF_CENTER) != 0) dtFmt |= DT_CENTER;
        else dtFmt |= DT_LEFT;

        InflateRect(&rc, -ScaleDpi(6), 0);
        DrawTextW(cd->nmcd.hdc, label.c_str(), -1, &rc, dtFmt);
        SelectObject(cd->nmcd.hdc, oldFont);
        return CDRF_SKIPDEFAULT;
    }
    }
    return CDRF_DODEFAULT;
}

LRESULT CALLBACK HeaderSubclassProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR /*dwRefData*/) {
    if (uMsg == WM_NCDESTROY) {
        RemoveWindowSubclass(hwnd, HeaderSubclassProc, uIdSubclass);
        return DefSubclassProc(hwnd, uMsg, wParam, lParam);
    }
    if (uMsg == WM_ERASEBKGND) {
        HDC hdc = reinterpret_cast<HDC>(wParam);
        RECT rc{};
        GetClientRect(hwnd, &rc);
        HBRUSH bg = CreateSolidBrush(g_app.darkMode ? DARK_HEADER_COLOR : LIGHT_HEADER_COLOR);
        FillRect(hdc, &rc, bg);
        DeleteObject(bg);
        return 1;
    }
    if (uMsg == WM_PAINT) {
        const LRESULT r = DefSubclassProc(hwnd, uMsg, wParam, lParam);
        RECT rc{};
        GetClientRect(hwnd, &rc);
        int fillLeft = 0;
        const int count = Header_GetItemCount(hwnd);
        for (int i = 0; i < count; ++i) {
            RECT itemRc{};
            if (Header_GetItemRect(hwnd, i, &itemRc)) {
                fillLeft = std::max(fillLeft, static_cast<int>(itemRc.right));
            }
        }
        if (fillLeft < rc.right) {
            HDC hdc = GetDC(hwnd);
            if (hdc) {
                const bool dark = g_app.darkMode;
                const COLORREF hdrBg = dark ? DARK_HEADER_COLOR : LIGHT_HEADER_COLOR;
                const COLORREF hdrBorder = dark ? DARK_BORDER_COLOR : LIGHT_BORDER_COLOR;
                RECT tail{ fillLeft, rc.top, rc.right, rc.bottom };
                HBRUSH bg = CreateSolidBrush(hdrBg);
                FillRect(hdc, &tail, bg);
                DeleteObject(bg);
                HPEN sepPen = CreatePen(PS_SOLID, 1, hdrBorder);
                HGDIOBJ oldPen = SelectObject(hdc, sepPen);
                MoveToEx(hdc, tail.left, tail.bottom - 1, nullptr);
                LineTo(hdc, tail.right, tail.bottom - 1);
                SelectObject(hdc, oldPen);
                DeleteObject(sepPen);
                ReleaseDC(hwnd, hdc);
            }
        }
        return r;
    }
    return DefSubclassProc(hwnd, uMsg, wParam, lParam);
}

void HideCustomToolTip() {
    if (g_app.hMain) {
        KillTimer(g_app.hMain, TIMER_TOOLTIP_SHOW);
        KillTimer(g_app.hMain, TIMER_TOOLTIP_POLL);
    }
    g_app.hTipPending = nullptr;
    g_app.hTipTarget = nullptr;
    if (g_app.hToolTip && IsWindowVisible(g_app.hToolTip)) {
        ShowWindow(g_app.hToolTip, SW_HIDE);
    }
}

void ScheduleCustomToolTip(HWND hCtrl) {
    if (!hCtrl || !g_app.hMain || !g_app.hToolTip) return;
    if (g_app.tipTexts.find(hCtrl) == g_app.tipTexts.end()) {
        HideCustomToolTip();
        return;
    }
    if (g_app.hTipTarget == hCtrl && IsWindowVisible(g_app.hToolTip)) return;
    if (g_app.hTipPending == hCtrl) return;
    if (g_app.hTipTarget && g_app.hTipTarget != hCtrl) {
        HideCustomToolTip();
    }
    g_app.hTipPending = hCtrl;
    SetTimer(g_app.hMain, TIMER_TOOLTIP_SHOW, 260, nullptr);
}

void ShowCustomToolTipFor(HWND hCtrl) {
    if (!hCtrl || !g_app.hToolTip || !IsWindow(hCtrl) || !IsWindowVisible(hCtrl)) {
        HideCustomToolTip();
        return;
    }
    auto it = g_app.tipTexts.find(hCtrl);
    if (it == g_app.tipTexts.end() || it->second.empty()) {
        HideCustomToolTip();
        return;
    }
    POINT cur{};
    GetCursorPos(&cur);
    RECT btnRc{};
    GetWindowRect(hCtrl, &btnRc);
    if (!PtInRect(&btnRc, cur)) {
        HideCustomToolTip();
        return;
    }

    g_app.tipCurrentText = it->second;
    g_app.hTipTarget = hCtrl;
    g_app.hTipPending = nullptr;

    HDC hdc = GetDC(g_app.hToolTip);
    HGDIOBJ oldFont = SelectObject(hdc, g_app.hFont);
    RECT calcRc{ 0, 0, ScaleDpi(320), 0 };
    DrawTextW(hdc, g_app.tipCurrentText.c_str(), -1, &calcRc, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
    SelectObject(hdc, oldFont);
    ReleaseDC(g_app.hToolTip, hdc);

    const int padX = ScaleDpi(10);
    const int padY = ScaleDpi(6);
    const int tipW = static_cast<int>(calcRc.right - calcRc.left) + padX * 2;
    const int tipH = static_cast<int>(calcRc.bottom - calcRc.top) + padY * 2;

    int x = btnRc.left + (static_cast<int>(btnRc.right - btnRc.left) - tipW) / 2;
    int y = btnRc.bottom + ScaleDpi(6);

    HMONITOR hMon = MonitorFromWindow(hCtrl, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{ sizeof(mi) };
    if (GetMonitorInfoW(hMon, &mi)) {
        if (x + tipW > mi.rcWork.right - ScaleDpi(6)) x = mi.rcWork.right - tipW - ScaleDpi(6);
        if (x < mi.rcWork.left + ScaleDpi(6)) x = mi.rcWork.left + ScaleDpi(6);
        if (y + tipH > mi.rcWork.bottom - ScaleDpi(6)) {
            y = btnRc.top - tipH - ScaleDpi(6);
        }
    }

    SetWindowPos(g_app.hToolTip, HWND_TOPMOST, x, y, tipW, tipH, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    InvalidateRect(g_app.hToolTip, nullptr, FALSE);
    if (g_app.hMain) {
        SetTimer(g_app.hMain, TIMER_TOOLTIP_POLL, 120, nullptr);
    }
}

LRESULT CALLBACK CustomToolTipWndProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    switch (uMsg) {
    case WM_NCHITTEST:
        return HTTRANSPARENT;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc{};
        GetClientRect(hwnd, &rc);
        const int w = rc.right - rc.left;
        const int h = rc.bottom - rc.top;
        if (w > 0 && h > 0) {
            HDC memDc = CreateCompatibleDC(hdc);
            HBITMAP memBmp = CreateCompatibleBitmap(hdc, w, h);
            HGDIOBJ oldBmp = SelectObject(memDc, memBmp);

            const bool dark = g_app.darkMode;
            const COLORREF outerCol = dark ? DARK_BG_COLOR : LIGHT_BG_COLOR;
            const COLORREF bgCol = dark ? RGB(46, 52, 64) : RGB(255, 255, 255);      // Nord Polar Night
            const COLORREF borderCol = dark ? RGB(76, 86, 106) : RGB(203, 210, 222); // Nord3
            const COLORREF textCol = dark ? RGB(236, 239, 244) : RGB(46, 52, 64);    // Nord Snow Storm

            {
                Gdiplus::Graphics g(memDc);
                g.Clear(ToGdipColor(outerCol));
                g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
                g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);

                Gdiplus::GraphicsPath path;
                AddRoundRectPath(path, 0.5f, 0.5f, static_cast<float>(w) - 1.5f, static_cast<float>(h) - 1.5f, ScaleDpiF(6.0f));
                Gdiplus::SolidBrush br(ToGdipColor(bgCol));
                Gdiplus::Pen pen(ToGdipColor(borderCol), 1.0f);
                g.FillPath(&br, &path);
                g.DrawPath(&pen, &path);
            }

            HGDIOBJ oldFont = SelectObject(memDc, g_app.hFont);
            SetBkMode(memDc, TRANSPARENT);
            SetTextColor(memDc, textCol);
            RECT txtRc{ ScaleDpi(10), ScaleDpi(6), w - ScaleDpi(10), h - ScaleDpi(6) };
            DrawTextW(memDc, g_app.tipCurrentText.c_str(), -1, &txtRc, DT_WORDBREAK | DT_LEFT | DT_NOPREFIX);
            SelectObject(memDc, oldFont);

            BitBlt(hdc, 0, 0, w, h, memDc, 0, 0, SRCCOPY);
            SelectObject(memDc, oldBmp);
            DeleteObject(memBmp);
            DeleteDC(memDc);
        }
        EndPaint(hwnd, &ps);
        return 0;
    }
    }
    return DefWindowProcW(hwnd, uMsg, wParam, lParam);
}

LRESULT CALLBACK OwnerButtonSubclassProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR /*dwRefData*/) {
    (void)uIdSubclass;
    switch (uMsg) {
    case WM_MOUSEMOVE:
        if (!GetPropW(hwnd, L"TD_HOV")) {
            SetPropW(hwnd, L"TD_HOV", reinterpret_cast<HANDLE>(1));
            TRACKMOUSEEVENT tme{ sizeof(tme), TME_LEAVE, hwnd, 0 };
            TrackMouseEvent(&tme);
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        ScheduleCustomToolTip(hwnd);
        break;
    case WM_MOUSELEAVE:
        if (GetPropW(hwnd, L"TD_HOV")) {
            RemovePropW(hwnd, L"TD_HOV");
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        if (g_app.hTipTarget == hwnd || g_app.hTipPending == hwnd) {
            HideCustomToolTip();
        }
        break;
    case WM_LBUTTONDOWN:
    case WM_RBUTTONDOWN:
    case WM_KEYDOWN:
        HideCustomToolTip();
        break;
    case WM_ERASEBKGND:
        return 1;
    case WM_NCDESTROY:
        RemovePropW(hwnd, L"TD_HOV");
        if (g_app.hTipTarget == hwnd || g_app.hTipPending == hwnd) {
            HideCustomToolTip();
        }
        RemoveWindowSubclass(hwnd, OwnerButtonSubclassProc, uIdSubclass);
        break;
    }
    return DefSubclassProc(hwnd, uMsg, wParam, lParam);
}

void AddToolTip(HWND /*hTip*/, HWND hCtrl, const wchar_t* text) {
    if (!hCtrl || !text) return;
    g_app.tipTexts[hCtrl] = text;
}

void UpdateToolTipText(HWND /*hTip*/, HWND hCtrl, const wchar_t* text) {
    if (!hCtrl || !text) return;
    g_app.tipTexts[hCtrl] = text;
    if (g_app.hTipTarget == hCtrl && g_app.hToolTip && IsWindowVisible(g_app.hToolTip)) {
        ShowCustomToolTipFor(hCtrl);
    }
}

void PaintInputBoxFrame(HDC hdc, const RECT& rc, HWND hEdit) {
    const int w = rc.right - rc.left;
    const int h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0) return;

    const bool dark = g_app.darkMode;
    const bool focused = (hEdit && GetFocus() == hEdit);
    const COLORREF parentBg = dark ? DARK_BG_COLOR : LIGHT_BG_COLOR;
    const COLORREF bgCol = dark ? DARK_EDIT_COLOR : LIGHT_EDIT_COLOR;
    const COLORREF borderCol = dark
        ? (focused ? DARK_FOCUS_BORDER : DARK_BORDER_COLOR)
        : (focused ? LIGHT_FOCUS_BORDER : LIGHT_BORDER_COLOR);

    HDC memDc = CreateCompatibleDC(hdc);
    HBITMAP memBmp = CreateCompatibleBitmap(hdc, w, h);
    HGDIOBJ oldBmp = SelectObject(memDc, memBmp);

    {
        Gdiplus::Graphics g(memDc);
        g.Clear(ToGdipColor(parentBg));
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);

        Gdiplus::GraphicsPath path;
        AddRoundRectPath(path, 0.5f, 0.5f, static_cast<float>(w) - 1.5f, static_cast<float>(h) - 1.5f, ScaleDpiF(5.0f));
        Gdiplus::SolidBrush br(ToGdipColor(bgCol));
        Gdiplus::Pen pen(ToGdipColor(borderCol), 1.0f);
        g.FillPath(&br, &path);
        g.DrawPath(&pen, &path);
    }

    BitBlt(hdc, rc.left, rc.top, w, h, memDc, 0, 0, SRCCOPY);
    SelectObject(memDc, oldBmp);
    DeleteObject(memBmp);
    DeleteDC(memDc);
}

LRESULT CALLBACK ProgressSubclassProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR /*dwRefData*/) {
    (void)uIdSubclass;
    if (uMsg == WM_ERASEBKGND) {
        return 1;
    }
    if (uMsg == WM_PAINT) {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc{};
        GetClientRect(hwnd, &rc);

        const bool dark = g_app.darkMode;
        const COLORREF trackCol = dark ? DARK_EDIT_COLOR : RGB(229, 231, 235);
        const COLORREF borderCol = dark ? DARK_BORDER_COLOR : LIGHT_BORDER_COLOR;

        HBRUSH brTrack = CreateSolidBrush(trackCol);
        FillRect(hdc, &rc, brTrack);
        DeleteObject(brTrack);

        RECT fillRc{};
        bool hasFill = false;
        const int innerW = std::max(0, static_cast<int>(rc.right - rc.left) - 2);
        if (g_app.scanMarqueeActive && innerW > 4) {
            const int segW = std::max(ScaleDpi(32), (innerW * 28) / 100);
            const int travel = innerW + segW;
            const int startX = ((g_app.scanMarqueePos * travel) / 100) - segW;
            const int drawL = std::max(rc.left + 1, rc.left + 1 + startX);
            const int drawR = std::min(rc.right - 1, rc.left + 1 + startX + segW);
            if (drawR > drawL) {
                fillRc = RECT{ drawL, rc.top + 1, drawR, rc.bottom - 1 };
                hasFill = true;
            }
        } else {
            PBRANGE range{};
            SendMessageW(hwnd, PBM_GETRANGE, FALSE, reinterpret_cast<LPARAM>(&range));
            const int pos = static_cast<int>(SendMessageW(hwnd, PBM_GETPOS, 0, 0));
            const int span = range.iHigh - range.iLow;
            if (span > 0 && pos > range.iLow) {
                const int clamped = std::min(pos, range.iHigh);
                const int fillW = MulDiv(innerW, clamped - range.iLow, span);
                if (fillW > 0) {
                    fillRc = RECT{ rc.left + 1, rc.top + 1, rc.left + 1 + fillW, rc.bottom - 1 };
                    hasFill = true;
                }
            }
        }

        if (hasFill) {
            HBRUSH brFill = CreateSolidBrush(g_app.isPaused.load() ? ACCENT_AMBER : ACCENT_BLUE);
            FillRect(hdc, &fillRc, brFill);
            DeleteObject(brFill);
        }

        if (!g_app.progressOverlayText.empty()) {
            RECT txtRc = rc;
            SetBkMode(hdc, TRANSPARENT);
            HGDIOBJ oldFont = SelectObject(hdc, g_app.hFontBold ? g_app.hFontBold : g_app.hFont);
            if (hasFill) {
                const int saved = SaveDC(hdc);
                IntersectClipRect(hdc, fillRc.left, fillRc.top, fillRc.right, fillRc.bottom);
                SetTextColor(hdc, RGB(255, 255, 255));
                DrawTextW(hdc, g_app.progressOverlayText.c_str(), -1, &txtRc,
                          DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
                RestoreDC(hdc, saved);

                const int saved2 = SaveDC(hdc);
                ExcludeClipRect(hdc, fillRc.left, fillRc.top, fillRc.right, fillRc.bottom);
                SetTextColor(hdc, dark ? DARK_TEXT_COLOR : LIGHT_TEXT_COLOR);
                DrawTextW(hdc, g_app.progressOverlayText.c_str(), -1, &txtRc,
                          DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
                RestoreDC(hdc, saved2);
            } else {
                SetTextColor(hdc, dark ? DARK_TEXT_COLOR : LIGHT_TEXT_COLOR);
                DrawTextW(hdc, g_app.progressOverlayText.c_str(), -1, &txtRc,
                          DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
            }
            SelectObject(hdc, oldFont);
        }

        HBRUSH brBorder = CreateSolidBrush(borderCol);
        FrameRect(hdc, &rc, brBorder);
        DeleteObject(brBorder);

        EndPaint(hwnd, &ps);
        return 0;
    }
    return DefSubclassProc(hwnd, uMsg, wParam, lParam);
}

// -----------------------------------------------------------------------------
// Pure-Win32 Filesystem Path Autocomplete (No Explorer / COM Dependencies)
// -----------------------------------------------------------------------------
std::vector<std::wstring> QueryDirectorySuggestions(const std::wstring& rawInput) {
    std::vector<std::wstring> out;
    std::wstring input = rawInput;
    while (!input.empty() && (input.front() == L' ' || input.front() == L'"')) input.erase(input.begin());
    for (wchar_t& ch : input) {
        if (ch == L'/') ch = L'\\';
    }

    // Drive suggestions if input is empty or just "C" / "Z:"
    if (input.size() <= 2 && input.find(L'\\') == std::wstring::npos) {
        const DWORD needed = GetLogicalDriveStringsW(0, nullptr);
        if (needed > 0) {
            std::vector<wchar_t> buf(static_cast<size_t>(needed) + 2, L'\0');
            if (GetLogicalDriveStringsW(needed, buf.data()) > 0) {
                const wchar_t* p = buf.data();
                while (*p != L'\0') {
                    std::wstring drv(p);
                    if (StartsWithOrdinalCI(drv, input)) {
                        out.push_back(drv);
                    }
                    p += wcslen(p) + 1;
                }
            }
        }
        return out;
    }

    const size_t lastSlash = input.rfind(L'\\');
    if (lastSlash == std::wstring::npos) return out;

    std::wstring parentDir = input.substr(0, lastSlash + 1);
    const std::wstring prefix = input.substr(lastSlash + 1);

    // Avoid scanning incomplete UNC server root like "\\" or "\\server\"
    if (parentDir.size() >= 2 && parentDir[0] == L'\\' && parentDir[1] == L'\\') {
        const size_t slashAfterServer = parentDir.find(L'\\', 2);
        if (slashAfterServer == std::wstring::npos || slashAfterServer == parentDir.size() - 1) {
            return out;
        }
    }

    if (!DirectoryExistsWin32(parentDir)) return out;

    const std::wstring mask = parentDir + prefix + L"*";
    WIN32_FIND_DATAW fd{};
    HANDLE hFind = FindFirstFileExW(
        mask.c_str(),
        FindExInfoBasic,
        &fd,
        FindExSearchLimitToDirectories,
        nullptr,
        FIND_FIRST_EX_LARGE_FETCH);

    if (hFind == INVALID_HANDLE_VALUE) {
        const DWORD err = GetLastError();
        if (err == ERROR_INVALID_PARAMETER || err == ERROR_NOT_SUPPORTED) {
            hFind = FindFirstFileExW(mask.c_str(), FindExInfoBasic, &fd, FindExSearchNameMatch, nullptr, 0);
        }
    }
    if (hFind == INVALID_HANDLE_VALUE) return out;

    ScopedFindHandle guard(hFind);
    do {
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0) continue;
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
        if (!StartsWithOrdinalCI(fd.cFileName, prefix)) continue;

        out.push_back(parentDir + fd.cFileName + L"\\");
        if (out.size() >= 80) break;
    } while (FindNextFileW(hFind, &fd));

    std::sort(out.begin(), out.end(), [](const std::wstring& a, const std::wstring& b) {
        return CompareOrdinalCI(a, b) < 0;
    });
    return out;
}

void HideAutoCompletePopup() {
    if (g_app.hAcPopup && IsWindowVisible(g_app.hAcPopup)) {
        ShowWindow(g_app.hAcPopup, SW_HIDE);
    }
    g_app.hAcTargetEdit = nullptr;
    g_app.acItems.clear();
}

void SetEditTextPreserveEnd(HWND target, const std::wstring& text) {
    g_app.acSuppressChange = true;
    SetWindowTextW(target, text.c_str());
    const int endPos = static_cast<int>(text.size());
    SendMessageW(target, EM_SETSEL, static_cast<WPARAM>(endPos), static_cast<LPARAM>(endPos));
    g_app.acSuppressChange = false;
}

void AcceptAutoCompleteItem(int idx) {
    if (!g_app.hAcTargetEdit || idx < 0 || static_cast<size_t>(idx) >= g_app.acItems.size()) return;
    HWND target = g_app.hAcTargetEdit;
    const std::wstring chosen = g_app.acItems[static_cast<size_t>(idx)];
    SetEditTextPreserveEnd(target, chosen);
    HideAutoCompletePopup();
    SetFocus(target);
}

void ShowAutoCompleteResults(HWND targetEdit, std::vector<std::wstring> items, int initialSel = -1) {
    if (!g_app.hAcPopup || !IsWindow(targetEdit) || GetFocus() != targetEdit) {
        HideAutoCompletePopup();
        return;
    }
    if (items.empty()) {
        HideAutoCompletePopup();
        return;
    }

    g_app.hAcTargetEdit = targetEdit;
    g_app.acItems = std::move(items);

    SendMessageW(g_app.hAcPopup, LB_RESETCONTENT, 0, 0);
    for (const auto& s : g_app.acItems) {
        SendMessageW(g_app.hAcPopup, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(s.c_str()));
    }
    if (initialSel >= 0 && initialSel < static_cast<int>(g_app.acItems.size())) {
        SendMessageW(g_app.hAcPopup, LB_SETCURSEL, static_cast<WPARAM>(initialSel), 0);
    }

    RECT rcEdit{};
    if (targetEdit == g_app.hEditLeft) {
        rcEdit = g_app.rcEditLeftBox;
        MapWindowPoints(g_app.hMain, HWND_DESKTOP, reinterpret_cast<POINT*>(&rcEdit), 2);
    } else if (targetEdit == g_app.hEditRight) {
        rcEdit = g_app.rcEditRightBox;
        MapWindowPoints(g_app.hMain, HWND_DESKTOP, reinterpret_cast<POINT*>(&rcEdit), 2);
    } else {
        GetWindowRect(targetEdit, &rcEdit);
        InflateRect(&rcEdit, ScaleDpi(7), ScaleDpi(4));
    }

    const int itemH = static_cast<int>(SendMessageW(g_app.hAcPopup, LB_GETITEMHEIGHT, 0, 0));
    const int visibleRows = std::min<int>(static_cast<int>(g_app.acItems.size()), 8);
    const int popupW = std::max(ScaleDpi(260), static_cast<int>(rcEdit.right - rcEdit.left));
    const int popupH = visibleRows * std::max(itemH, ScaleDpi(18)) + ScaleDpi(4);

    SetWindowPos(g_app.hAcPopup, HWND_TOPMOST,
                 rcEdit.left, rcEdit.bottom + 1, popupW, popupH,
                 SWP_NOACTIVATE | SWP_SHOWWINDOW);
    InvalidateRect(g_app.hAcPopup, nullptr, TRUE);
}

void HandleTabAutoCompleteResult(HWND targetEdit, std::vector<std::wstring> items) {
    if (!IsWindow(targetEdit) || GetFocus() != targetEdit || items.empty()) {
        HideAutoCompletePopup();
        return;
    }
    if (items.size() == 1) {
        SetEditTextPreserveEnd(targetEdit, items[0]);
        HideAutoCompletePopup();
        return;
    }

    const std::wstring current = GetWindowTextStr(targetEdit);
    const std::wstring lcp = ComputeLongestCommonPrefixCI(items);
    if (lcp.size() > current.size()) {
        SetEditTextPreserveEnd(targetEdit, lcp);
    }
    ShowAutoCompleteResults(targetEdit, std::move(items), -1);
}

void TriggerAsyncAutoComplete(HWND editHwnd, bool tabTriggered = false) {
    if (g_app.isClosing.load(std::memory_order_relaxed)) return;
    const std::wstring text = GetWindowTextStr(editHwnd);
    const uint64_t gen = g_app.acGen.fetch_add(1, std::memory_order_relaxed) + 1;
    HWND notifyWnd = g_app.hMain;
    std::thread([notifyWnd, editHwnd, text, gen, tabTriggered]() {
        auto res = std::make_unique<AutoCompleteResult>();
        res->targetEdit = editHwnd;
        res->generation = gen;
        res->tabTriggered = tabTriggered;
        res->suggestions = QueryDirectorySuggestions(text);
        if (!g_app.isClosing.load(std::memory_order_relaxed) && IsWindow(notifyWnd)) {
            AutoCompleteResult* raw = res.release();
            if (!PostMessageW(notifyWnd, WM_APP_AC_RESULTS, 0, reinterpret_cast<LPARAM>(raw))) {
                delete raw;
            }
        }
    }).detach();
}

LRESULT CALLBACK AutoCompleteListSubclassProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR /*dwRefData*/) {
    (void)uIdSubclass;
    if (uMsg == WM_LBUTTONUP) {
        const LRESULT res = DefSubclassProc(hwnd, uMsg, wParam, lParam);
        const int sel = static_cast<int>(SendMessageW(hwnd, LB_GETCURSEL, 0, 0));
        if (sel != LB_ERR) {
            AcceptAutoCompleteItem(sel);
        }
        return res;
    }
    return DefSubclassProc(hwnd, uMsg, wParam, lParam);
}

// -----------------------------------------------------------------------------
// Fast Parallel Win32 Scanner (Optional Subdirs + Missing Target Support)
// -----------------------------------------------------------------------------
bool IsTwinDiskTempFile(const wchar_t* fileName) {
    const size_t len = wcslen(fileName);
    return len > 8 && _wcsnicmp(fileName, L"~td_", 4) == 0 && _wcsicmp(fileName + len - 4, L".tmp") == 0;
}

bool IsStaleOrphanTempFile(const WIN32_FIND_DATAW& fd, uint64_t nowFt) {
    if (!IsTwinDiskTempFile(fd.cFileName)) return false;
    const uint64_t writeFt = FileTimeToUInt64(fd.ftLastWriteTime);
    return nowFt > writeFt && (nowFt - writeFt) >= ORPHAN_TMP_MAX_AGE_100NS;
}

void CleanupOrphanTempFiles(const std::vector<std::wstring>& orphans, const std::atomic<bool>& cancelFlag) {
    for (const std::wstring& path : orphans) {
        if (cancelFlag.load(std::memory_order_relaxed) || g_app.isClosing.load(std::memory_order_relaxed)) {
            break;
        }
        const std::wstring lp = ToWin32LongPath(path);
        DeleteFileW(lp.c_str());
    }
}

bool ScanDirectoryTree(
    const std::wstring& rootDir,
    bool recursive,
    const LangStrings& tr,
    std::atomic<bool>& cancelFlag,
    std::atomic<size_t>& filesScanned,
    std::atomic<size_t>& dirsScanned,
    std::vector<FileEntry>& outFiles,
    std::vector<std::wstring>& outOrphans,
    std::wstring& outError,
    bool& outMissing,
    bool& outCancelled)
{
    outFiles.clear();
    outOrphans.clear();
    outMissing = false;
    outCancelled = false;

    FILETIME nowFileTime{};
    GetSystemTimeAsFileTime(&nowFileTime);
    const uint64_t nowFt = FileTimeToUInt64(nowFileTime);

    if (!DirectoryExistsWin32(rootDir)) {
        outMissing = true;
        outError = tr.errFolderNotFound + rootDir;
        return false;
    }

    std::vector<std::wstring> stack;
    stack.push_back(L"");
    outFiles.reserve(256);

    while (!stack.empty()) {
        if (cancelFlag.load(std::memory_order_relaxed)) {
            outCancelled = true;
            return false;
        }

        const std::wstring relDir = std::move(stack.back());
        stack.pop_back();
        dirsScanned.fetch_add(1, std::memory_order_relaxed);

        const std::wstring fullDir = relDir.empty() ? rootDir : JoinPath(rootDir, relDir);
        const std::wstring rawMask = MakeSearchMask(fullDir);
        WIN32_FIND_DATAW fd{};

        HANDLE hFind = FindFirstFileExW(
            rawMask.c_str(),
            FindExInfoBasic,
            &fd,
            FindExSearchNameMatch,
            nullptr,
            FIND_FIRST_EX_LARGE_FETCH);

        if (hFind == INVALID_HANDLE_VALUE) {
            const DWORD err = GetLastError();
            if (err == ERROR_INVALID_PARAMETER || err == ERROR_NOT_SUPPORTED) {
                hFind = FindFirstFileExW(
                    rawMask.c_str(),
                    FindExInfoBasic,
                    &fd,
                    FindExSearchNameMatch,
                    nullptr,
                    0);
            }
        }

        if (hFind == INVALID_HANDLE_VALUE && rawMask.size() >= 240) {
            const std::wstring longMask = ToWin32LongPath(rawMask);
            hFind = FindFirstFileExW(longMask.c_str(), FindExInfoBasic, &fd, FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
        }

        if (hFind == INVALID_HANDLE_VALUE) {
            const DWORD err = GetLastError();
            if (err == ERROR_FILE_NOT_FOUND || err == ERROR_NO_MORE_FILES) {
                continue;
            }
            if (relDir.empty()) {
                wchar_t msgBuf[512]{};
                _snwprintf_s(msgBuf, _countof(msgBuf), _TRUNCATE, tr.errScanCodeFmt, err, fullDir.c_str());
                outError = msgBuf;
                return false;
            }
            continue;
        }

        ScopedFindHandle findGuard(hFind);
        std::vector<std::wstring> subDirs;

        do {
            if (cancelFlag.load(std::memory_order_relaxed)) {
                outCancelled = true;
                return false;
            }

            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
                if (recursive &&
                    wcscmp(fd.cFileName, L".") != 0 &&
                    wcscmp(fd.cFileName, L"..") != 0 &&
                    (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) == 0)
                {
                    subDirs.push_back(relDir.empty() ? std::wstring(fd.cFileName) : (relDir + L"\\" + fd.cFileName));
                }
                continue;
            }

            if (IsTwinDiskTempFile(fd.cFileName)) {
                if (IsStaleOrphanTempFile(fd, nowFt)) {
                    outOrphans.push_back(JoinPath(fullDir, fd.cFileName));
                }
                continue;
            }

            FileEntry entry;
            entry.name = relDir.empty() ? std::wstring(fd.cFileName) : (relDir + L"\\" + fd.cFileName);
            entry.ext = ExtractExtensionLower(fd.cFileName);
            entry.size = (static_cast<uint64_t>(fd.nFileSizeHigh) << 32) | static_cast<uint64_t>(fd.nFileSizeLow);
            entry.isReadOnly = (fd.dwFileAttributes & FILE_ATTRIBUTE_READONLY) != 0;
            entry.ftCreate = fd.ftCreationTime;
            entry.ftAccess = fd.ftLastAccessTime;
            entry.ftWrite = fd.ftLastWriteTime;
            outFiles.push_back(std::move(entry));
            filesScanned.fetch_add(1, std::memory_order_relaxed);
        } while (FindNextFileW(hFind, &fd));

        const DWORD lastErr = GetLastError();
        if (lastErr != ERROR_NO_MORE_FILES) {
            wchar_t msgBuf[512]{};
            _snwprintf_s(msgBuf, _countof(msgBuf), _TRUNCATE, tr.errEnumCodeFmt, lastErr, fullDir.c_str());
            outError = msgBuf;
            return false;
        }

        if (recursive && !subDirs.empty()) {
            for (auto it = subDirs.rbegin(); it != subDirs.rend(); ++it) {
                stack.push_back(std::move(*it));
            }
        }
    }

    std::sort(outFiles.begin(), outFiles.end(), [](const FileEntry& a, const FileEntry& b) {
        return CompareOrdinalCI(a.name, b.name) < 0;
    });
    return true;
}

SyncAction ComputeDefaultAction(const CompareItem& item, bool asymmetric) {
    switch (item.state) {
    case CompareState::LeftToRight:
        return SyncAction::CopyL2R;
    case CompareState::RightToLeft:
        if (asymmetric) {
            return item.hasLeft ? SyncAction::CopyL2R : SyncAction::DeleteRight;
        }
        return SyncAction::CopyR2L;
    case CompareState::Conflict:
        return SyncAction::Conflict;
    case CompareState::Identical:
    default:
        return SyncAction::Equal;
    }
}

std::unique_ptr<ScanResult> ExecuteParallelScanAndCompare(
    const std::wstring& leftDir,
    const std::wstring& rightDir,
    bool recursive,
    bool asymmetric,
    Lang lang)
{
    const LangStrings& tr = kLangTable[static_cast<size_t>(lang)];
    auto result = std::make_unique<ScanResult>();
    result->leftDir = leftDir;
    result->rightDir = rightDir;

    const ULONGLONG t0 = GetTickCount64();

    std::vector<FileEntry> leftFiles;
    std::vector<FileEntry> rightFiles;
    std::vector<std::wstring> leftOrphans;
    std::vector<std::wstring> rightOrphans;
    std::wstring leftErr, rightErr;
    bool leftOk = false, rightOk = false;
    bool leftMissing = false, rightMissing = false;
    bool leftCancelled = false, rightCancelled = false;

    std::thread tLeft([&]() {
        leftOk = ScanDirectoryTree(leftDir, recursive, tr, g_app.cancelScan,
                                   g_app.scanFilesCount, g_app.scanDirsCount,
                                   leftFiles, leftOrphans, leftErr, leftMissing, leftCancelled);
    });
    std::thread tRight([&]() {
        rightOk = ScanDirectoryTree(rightDir, recursive, tr, g_app.cancelScan,
                                    g_app.scanFilesCount, g_app.scanDirsCount,
                                    rightFiles, rightOrphans, rightErr, rightMissing, rightCancelled);
    });
    tLeft.join();
    tRight.join();

    if (leftCancelled || rightCancelled) {
        result->success = false;
        result->cancelled = true;
        result->elapsedMs = GetTickCount64() - t0;
        return result;
    }

    if (!leftOrphans.empty()) {
        CleanupOrphanTempFiles(leftOrphans, g_app.cancelScan);
    }
    if (!rightOrphans.empty()) {
        CleanupOrphanTempFiles(rightOrphans, g_app.cancelScan);
    }

    // Allow comparing if one side is an uncreated destination folder whose root drive/share is reachable
    if (!leftOk && leftMissing && rightOk && HasReachableRoot(leftDir)) {
        leftOk = true;
        result->leftMissing = true;
    } else if (!rightOk && rightMissing && leftOk && HasReachableRoot(rightDir)) {
        rightOk = true;
        result->rightMissing = true;
    }

    if (!leftOk || !rightOk) {
        result->success = false;
        result->errorMessage = !leftOk ? leftErr : rightErr;
        result->elapsedMs = GetTickCount64() - t0;
        return result;
    }

    size_t i = 0;
    size_t j = 0;
    result->items.reserve(leftFiles.size() + rightFiles.size());
    std::set<std::wstring> extSet;

    auto makeLeftOnly = [&](const FileEntry& f) {
        CompareItem item;
        item.displayName = f.name;
        item.leftName = f.name;
        item.ext = f.ext;
        item.hasLeft = true;
        item.leftReadOnly = f.isReadOnly;
        item.leftSize = f.size;
        item.leftCreate = f.ftCreate;
        item.leftAccess = f.ftAccess;
        item.leftWrite = f.ftWrite;
        item.leftSizeStr = FormatSizeSpaced(f.size);
        item.leftDateStr = FormatFileTimeLocal(f.ftWrite);
        item.state = CompareState::LeftToRight;
        item.action = ComputeDefaultAction(item, asymmetric);
        extSet.insert(item.ext);
        result->items.push_back(std::move(item));
    };

    auto makeRightOnly = [&](const FileEntry& f) {
        CompareItem item;
        item.displayName = f.name;
        item.rightName = f.name;
        item.ext = f.ext;
        item.hasRight = true;
        item.rightReadOnly = f.isReadOnly;
        item.rightSize = f.size;
        item.rightCreate = f.ftCreate;
        item.rightAccess = f.ftAccess;
        item.rightWrite = f.ftWrite;
        item.rightSizeStr = FormatSizeSpaced(f.size);
        item.rightDateStr = FormatFileTimeLocal(f.ftWrite);
        item.state = CompareState::RightToLeft;
        item.action = ComputeDefaultAction(item, asymmetric);
        extSet.insert(item.ext);
        result->items.push_back(std::move(item));
    };

    auto makeBoth = [&](const FileEntry& l, const FileEntry& r) {
        CompareItem item;
        item.displayName = l.name;
        item.leftName = l.name;
        item.rightName = r.name;
        item.ext = l.ext;
        item.hasLeft = true;
        item.hasRight = true;
        item.leftReadOnly = l.isReadOnly;
        item.rightReadOnly = r.isReadOnly;
        item.leftSize = l.size;
        item.rightSize = r.size;
        item.leftCreate = l.ftCreate;
        item.leftAccess = l.ftAccess;
        item.leftWrite = l.ftWrite;
        item.rightCreate = r.ftCreate;
        item.rightAccess = r.ftAccess;
        item.rightWrite = r.ftWrite;
        item.leftSizeStr = FormatSizeSpaced(l.size);
        item.rightSizeStr = FormatSizeSpaced(r.size);
        item.leftDateStr = FormatFileTimeLocal(l.ftWrite);
        item.rightDateStr = FormatFileTimeLocal(r.ftWrite);

        const uint64_t tL = FileTimeToUInt64(l.ftWrite);
        const uint64_t tR = FileTimeToUInt64(r.ftWrite);
        const uint64_t diff = (tL >= tR) ? (tL - tR) : (tR - tL);

        if (diff <= FILETIME_TOLERANCE_2S) {
            item.state = (l.size == r.size) ? CompareState::Identical : CompareState::Conflict;
        } else if (tL > tR) {
            item.state = CompareState::LeftToRight;
        } else {
            item.state = CompareState::RightToLeft;
        }

        item.action = ComputeDefaultAction(item, asymmetric);
        extSet.insert(item.ext);
        result->items.push_back(std::move(item));
    };

    while (i < leftFiles.size() && j < rightFiles.size()) {
        const int cmp = CompareOrdinalCI(leftFiles[i].name, rightFiles[j].name);
        if (cmp < 0) {
            makeLeftOnly(leftFiles[i++]);
        } else if (cmp > 0) {
            makeRightOnly(rightFiles[j++]);
        } else {
            makeBoth(leftFiles[i++], rightFiles[j++]);
        }
    }
    while (i < leftFiles.size()) makeLeftOnly(leftFiles[i++]);
    while (j < rightFiles.size()) makeRightOnly(rightFiles[j++]);

    bool hasNoExt = false;
    for (const auto& e : extSet) {
        if (e.empty()) {
            hasNoExt = true;
        } else {
            result->uniqueExts.push_back(e);
        }
    }
    if (hasNoExt) {
        result->uniqueExts.push_back(L"");
    }

    result->elapsedMs = GetTickCount64() - t0;
    result->success = true;
    return result;
}

// -----------------------------------------------------------------------------
// Custom Pure-Win32 Folder Picker Modal (TreeView + ListView + Autocomplete)
// -----------------------------------------------------------------------------
struct PickerItem {
    std::wstring name;
    std::wstring fullPath;
    std::wstring dateStr;
    std::wstring typeLabel;
    FILETIME     ftWrite{};
    bool         isParent = false;
    bool         isDrive = false;
};

struct DirMetaEntry {
    std::wstring name;
    FILETIME     ftWrite{};
};

struct TreeNodeData {
    std::wstring fullPath;
    bool         populated = false;
};

struct FolderPickerState {
    HWND                    hDlg = nullptr;
    HWND                    hOwner = nullptr;
    HWND                    hEditPath = nullptr;
    HWND                    hBtnGo = nullptr;
    HWND                    hBtnUp = nullptr;
    HWND                    hTree = nullptr;
    HWND                    hList = nullptr;
    HWND                    hLblSelected = nullptr;
    HWND                    hBtnOk = nullptr;
    HWND                    hBtnCancel = nullptr;
    RECT                    rcEditBox{};
    int                     sortCol = 0;
    bool                    sortAsc = true;
    std::wstring            currentDir;
    std::wstring            selectedResult;
    std::vector<PickerItem> entries;
    std::vector<std::unique_ptr<TreeNodeData>> treeNodes;
    bool                    running = true;
    bool                    accepted = false;
    bool                    syncingTree = false;
};

std::wstring GetDriveTypeLabel(const std::wstring& root) {
    const LangStrings& tr = Tr();
    switch (GetDriveTypeW(root.c_str())) {
    case DRIVE_FIXED:     return tr.pkDriveLocal;
    case DRIVE_REMOTE:    return tr.pkDriveRemote;
    case DRIVE_REMOVABLE: return tr.pkDriveRemovable;
    case DRIVE_CDROM:     return tr.pkDriveOptical;
    case DRIVE_RAMDISK:   return tr.pkDriveRam;
    default:              return tr.pkDriveGeneric;
    }
}

std::vector<DirMetaEntry> EnumerateSubdirectoriesWithDates(const std::wstring& dir) {
    std::vector<DirMetaEntry> dirs;
    const std::wstring rawMask = MakeSearchMask(dir);
    WIN32_FIND_DATAW fd{};
    HANDLE hFind = FindFirstFileExW(
        rawMask.c_str(),
        FindExInfoBasic,
        &fd,
        FindExSearchLimitToDirectories,
        nullptr,
        FIND_FIRST_EX_LARGE_FETCH);

    if (hFind == INVALID_HANDLE_VALUE && (GetLastError() == ERROR_INVALID_PARAMETER || GetLastError() == ERROR_NOT_SUPPORTED)) {
        hFind = FindFirstFileExW(rawMask.c_str(), FindExInfoBasic, &fd, FindExSearchNameMatch, nullptr, 0);
    }
    if (hFind == INVALID_HANDLE_VALUE && rawMask.size() >= 240) {
        const std::wstring longMask = ToWin32LongPath(rawMask);
        hFind = FindFirstFileExW(longMask.c_str(), FindExInfoBasic, &fd, FindExSearchLimitToDirectories, nullptr, FIND_FIRST_EX_LARGE_FETCH);
    }
    if (hFind == INVALID_HANDLE_VALUE) return dirs;

    ScopedFindHandle guard(hFind);
    do {
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0) continue;
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
        DirMetaEntry entry;
        entry.name = fd.cFileName;
        entry.ftWrite = fd.ftLastWriteTime;
        dirs.push_back(std::move(entry));
    } while (FindNextFileW(hFind, &fd));

    std::sort(dirs.begin(), dirs.end(), [](const DirMetaEntry& a, const DirMetaEntry& b) {
        return CompareOrdinalCI(a.name, b.name) < 0;
    });
    return dirs;
}

void SortPickerEntries(FolderPickerState& st) {
    if (st.entries.size() <= 1) return;
    auto beginIt = st.entries.begin();
    if (beginIt->isParent) {
        ++beginIt;
    }
    if (beginIt == st.entries.end()) return;

    const int col = st.sortCol;
    const bool asc = st.sortAsc;

    std::sort(beginIt, st.entries.end(), [col, asc](const PickerItem& a, const PickerItem& b) {
        int cmp = 0;
        switch (col) {
        case 1: {
            if (a.isDrive != b.isDrive) {
                cmp = a.isDrive ? 1 : -1;
            } else {
                const uint64_t ta = FileTimeToUInt64(a.ftWrite);
                const uint64_t tb = FileTimeToUInt64(b.ftWrite);
                cmp = (ta < tb) ? -1 : ((ta > tb) ? 1 : 0);
            }
            break;
        }
        case 2:
            cmp = CompareOrdinalCI(a.typeLabel, b.typeLabel);
            break;
        case 0:
        default:
            cmp = CompareOrdinalCI(a.name, b.name);
            break;
        }
        if (cmp == 0) {
            cmp = CompareOrdinalCI(a.name, b.name);
        }
        return asc ? (cmp < 0) : (cmp > 0);
    });
}

void UpdatePickerListColumnWidths(FolderPickerState& st) {
    if (!st.hList) return;
    RECT cli{};
    GetClientRect(st.hList, &cli);
    const int clientW = cli.right - cli.left;
    if (clientW <= 0) return;

    const int colDateW = ScaleDpi(130);
    const int colTypeW = ScaleDpi(115);
    const int colNameW = std::max(ScaleDpi(110), clientW - colDateW - colTypeW);
    ListView_SetColumnWidth(st.hList, 0, colNameW);
    ListView_SetColumnWidth(st.hList, 1, colDateW);
    ListView_SetColumnWidth(st.hList, 2, colTypeW);

    if (HWND hHdr = ListView_GetHeader(st.hList)) {
        InvalidateRect(hHdr, nullptr, FALSE);
    }
}

void RefreshPickerListItems(FolderPickerState& st) {
    SendMessageW(st.hList, WM_SETREDRAW, FALSE, 0);
    ListView_DeleteAllItems(st.hList);
    for (size_t i = 0; i < st.entries.size(); ++i) {
        LVITEMW lvi{};
        lvi.mask = LVIF_TEXT;
        lvi.iItem = static_cast<int>(i);
        lvi.iSubItem = 0;
        lvi.pszText = const_cast<LPWSTR>(st.entries[i].name.c_str());
        ListView_InsertItem(st.hList, &lvi);
        ListView_SetItemText(st.hList, static_cast<int>(i), 1, const_cast<LPWSTR>(st.entries[i].dateStr.c_str()));
        ListView_SetItemText(st.hList, static_cast<int>(i), 2, const_cast<LPWSTR>(st.entries[i].typeLabel.c_str()));
    }
    if (!st.entries.empty()) {
        ListView_SetItemState(st.hList, 0, LVIS_FOCUSED, LVIS_FOCUSED);
    }
    SendMessageW(st.hList, WM_SETREDRAW, TRUE, 0);
    UpdatePickerListColumnWidths(st);
    InvalidateRect(st.hList, nullptr, FALSE);
}

std::wstring FindDeepestExistingDir(const std::wstring& rawPath) {
    std::wstring p = TrimPath(rawPath);
    while (!p.empty()) {
        if (DirectoryExistsWin32(p)) return p;
        if (p.size() <= 3 && p[1] == L':') break;
        if (p.size() > 2 && p[0] == L'\\' && p[1] == L'\\') {
            const size_t s1 = p.find(L'\\', 2);
            const size_t s2 = (s1 == std::wstring::npos) ? std::wstring::npos : p.find(L'\\', s1 + 1);
            if (s2 == std::wstring::npos) break;
        }
        const size_t slash = p.rfind(L'\\');
        if (slash == std::wstring::npos) break;
        p = p.substr(0, slash);
        if (p.size() == 2 && p[1] == L':') {
            p.push_back(L'\\');
        }
    }
    return L"";
}

HTREEITEM AddTreeFolderItem(FolderPickerState& st, HTREEITEM hParent, const std::wstring& label, const std::wstring& fullPath, bool hasChildrenHint) {
    auto node = std::make_unique<TreeNodeData>();
    node->fullPath = fullPath;
    node->populated = false;
    TreeNodeData* rawPtr = node.get();
    st.treeNodes.push_back(std::move(node));

    TVINSERTSTRUCTW tvis{};
    tvis.hParent = hParent;
    tvis.hInsertAfter = TVI_LAST;
    tvis.item.mask = TVIF_TEXT | TVIF_PARAM | TVIF_CHILDREN;
    tvis.item.pszText = const_cast<LPWSTR>(label.c_str());
    tvis.item.lParam = reinterpret_cast<LPARAM>(rawPtr);
    tvis.item.cChildren = hasChildrenHint ? 1 : 0;
    return TreeView_InsertItem(st.hTree, &tvis);
}

void PopulateTreeDrives(FolderPickerState& st) {
    TreeView_DeleteAllItems(st.hTree);
    st.treeNodes.clear();

    const DWORD needed = GetLogicalDriveStringsW(0, nullptr);
    if (needed > 0) {
        std::vector<wchar_t> buf(static_cast<size_t>(needed) + 2, L'\0');
        if (GetLogicalDriveStringsW(needed, buf.data()) > 0) {
            const wchar_t* p = buf.data();
            while (*p != L'\0') {
                const std::wstring drv(p);
                const std::wstring label = drv + L" (" + GetDriveTypeLabel(drv) + L")";
                AddTreeFolderItem(st, TVI_ROOT, label, drv, true);
                p += wcslen(p) + 1;
            }
        }
    }
}

void ExpandTreeNodeChildren(FolderPickerState& st, HTREEITEM hItem) {
    TVITEMW tvi{};
    tvi.mask = TVIF_PARAM;
    tvi.hItem = hItem;
    if (!TreeView_GetItem(st.hTree, &tvi)) return;
    auto* data = reinterpret_cast<TreeNodeData*>(tvi.lParam);
    if (!data || data->populated) return;
    data->populated = true;

    const auto subdirs = EnumerateSubdirectoriesWithDates(data->fullPath);
    for (const auto& entry : subdirs) {
        AddTreeFolderItem(st, hItem, entry.name, JoinPath(data->fullPath, entry.name), true);
    }

    TVITEMW upd{};
    upd.mask = TVIF_CHILDREN;
    upd.hItem = hItem;
    upd.cChildren = subdirs.empty() ? 0 : 1;
    TreeView_SetItem(st.hTree, &upd);
}

void SyncTreeToPath(FolderPickerState& st, const std::wstring& path) {
    if (!st.hTree || path.empty()) return;
    const std::wstring target = TrimPath(path);
    if (target.empty()) return;

    st.syncingTree = true;
    HTREEITEM hCur = TreeView_GetRoot(st.hTree);
    HTREEITEM hFound = nullptr;

    while (hCur) {
        HTREEITEM hMatch = nullptr;
        for (HTREEITEM it = hCur; it != nullptr; it = TreeView_GetNextSibling(st.hTree, it)) {
            TVITEMW tvi{};
            tvi.mask = TVIF_PARAM;
            tvi.hItem = it;
            if (!TreeView_GetItem(st.hTree, &tvi)) continue;
            auto* data = reinterpret_cast<TreeNodeData*>(tvi.lParam);
            if (!data) continue;

            if (CompareOrdinalCI(data->fullPath, target) == 0) {
                hFound = it;
                hMatch = it;
                break;
            }
            if (StartsWithOrdinalCI(target, data->fullPath)) {
                const bool exactSeg = (data->fullPath.back() == L'\\') ||
                    (target.size() > data->fullPath.size() && target[data->fullPath.size()] == L'\\');
                if (exactSeg) {
                    hMatch = it;
                    break;
                }
            }
        }

        if (!hMatch) break;
        if (hFound) break;

        ExpandTreeNodeChildren(st, hMatch);
        TreeView_Expand(st.hTree, hMatch, TVE_EXPAND);
        hCur = TreeView_GetChild(st.hTree, hMatch);
    }

    if (hFound) {
        TreeView_SelectItem(st.hTree, hFound);
        TreeView_EnsureVisible(st.hTree, hFound);
    }
    st.syncingTree = false;
}

void PickerUpdateSelectionLabel(FolderPickerState& st) {
    const LangStrings& tr = Tr();
    std::wstring target = st.currentDir;
    const int sel = ListView_GetNextItem(st.hList, -1, LVNI_SELECTED);
    if (sel >= 0 && static_cast<size_t>(sel) < st.entries.size()) {
        if (!st.entries[static_cast<size_t>(sel)].isParent) {
            target = st.entries[static_cast<size_t>(sel)].fullPath;
        }
    }
    const std::wstring label = std::wstring(tr.pkSelectedPrefix) + (target.empty() ? tr.pkSelectDriveHint : target);
    SetWindowTextW(st.hLblSelected, label.c_str());
    EnableWindow(st.hBtnOk, !target.empty());
}

void PickerPopulate(FolderPickerState& st, const std::wstring& path, bool syncTree = true) {
    const LangStrings& tr = Tr();
    st.entries.clear();

    const std::wstring cleanPath = TrimPath(path);
    if (cleanPath.empty() || !DirectoryExistsWin32(cleanPath)) {
        st.currentDir.clear();
        g_app.acSuppressChange = true;
        SetWindowTextW(st.hEditPath, L"");
        g_app.acSuppressChange = false;
        EnableWindow(st.hBtnUp, FALSE);

        const DWORD needed = GetLogicalDriveStringsW(0, nullptr);
        if (needed > 0) {
            std::vector<wchar_t> buf(static_cast<size_t>(needed) + 2, L'\0');
            if (GetLogicalDriveStringsW(needed, buf.data()) > 0) {
                const wchar_t* p = buf.data();
                while (*p != L'\0') {
                    PickerItem item;
                    item.name = p;
                    item.fullPath = p;
                    item.typeLabel = GetDriveTypeLabel(item.fullPath);
                    item.isDrive = true;
                    st.entries.push_back(std::move(item));
                    p += wcslen(p) + 1;
                }
            }
        }
    } else {
        st.currentDir = cleanPath;
        g_app.acSuppressChange = true;
        SetWindowTextW(st.hEditPath, st.currentDir.c_str());
        g_app.acSuppressChange = false;
        EnableWindow(st.hBtnUp, TRUE);

        const auto dirs = EnumerateSubdirectoriesWithDates(st.currentDir);
        for (const auto& dirEntry : dirs) {
            PickerItem d;
            d.name = dirEntry.name;
            d.fullPath = JoinPath(st.currentDir, dirEntry.name);
            d.ftWrite = dirEntry.ftWrite;
            d.dateStr = FormatFileTimeLocal(dirEntry.ftWrite);
            d.typeLabel = tr.pkFolderType;
            st.entries.push_back(std::move(d));
        }
    }

    SortPickerEntries(st);
    RefreshPickerListItems(st);
    PickerUpdateSelectionLabel(st);
    if (syncTree && !st.currentDir.empty()) {
        SyncTreeToPath(st, st.currentDir);
    }
}

void PickerNavigateUp(FolderPickerState& st) {
    if (st.currentDir.empty()) return;

    if (st.currentDir.size() <= 3 && st.currentDir[1] == L':') {
        PickerPopulate(st, L"");
        return;
    }

    if (st.currentDir.size() > 2 && st.currentDir[0] == L'\\' && st.currentDir[1] == L'\\') {
        const size_t firstSlash = st.currentDir.find(L'\\', 2);
        const size_t secondSlash = (firstSlash == std::wstring::npos) ? std::wstring::npos : st.currentDir.find(L'\\', firstSlash + 1);
        if (secondSlash == std::wstring::npos) {
            PickerPopulate(st, L"");
            return;
        }
    }

    const size_t pos = st.currentDir.rfind(L'\\');
    if (pos == std::wstring::npos) {
        PickerPopulate(st, L"");
        return;
    }
    std::wstring parent = st.currentDir.substr(0, pos);
    if (parent.size() == 2 && parent[1] == L':') {
        parent.push_back(L'\\');
    }
    PickerPopulate(st, parent);
}

void PickerActivateItem(FolderPickerState& st, int idx) {
    if (idx < 0 || static_cast<size_t>(idx) >= st.entries.size()) return;
    const PickerItem& item = st.entries[static_cast<size_t>(idx)];
    if (item.isParent) {
        PickerNavigateUp(st);
    } else {
        PickerPopulate(st, item.fullPath);
    }
}

void PickerAcceptCurrent(FolderPickerState& st) {
    std::wstring target = st.currentDir;
    const int sel = ListView_GetNextItem(st.hList, -1, LVNI_SELECTED);
    if (sel >= 0 && static_cast<size_t>(sel) < st.entries.size()) {
        if (!st.entries[static_cast<size_t>(sel)].isParent) {
            target = st.entries[static_cast<size_t>(sel)].fullPath;
        }
    }
    if (!target.empty() && DirectoryExistsWin32(target)) {
        st.selectedResult = target;
        st.accepted = true;
        st.running = false;
    } else {
        MessageBoxW(st.hDlg, Tr().pkInvalidFolder, L"TwinDisk", MB_ICONWARNING | MB_OK);
    }
}

void PickerLayout(FolderPickerState& st, int w, int h) {
    const int pad = ScaleDpi(10);
    const int gap = ScaleDpi(6);
    const int rowH = ScaleDpi(26);
    const int btnGoW = ScaleDpi(32);
    const int btnUpW = ScaleDpi(32);
    const int btnActionW = ScaleDpi(140);

    if (st.rcEditBox.right > st.rcEditBox.left) {
        InvalidateRect(st.hDlg, &st.rcEditBox, TRUE);
    }
    const int editW = std::max(ScaleDpi(120), w - pad * 2 - btnGoW - btnUpW - gap * 2);
    st.rcEditBox = RECT{ pad, pad, pad + editW, pad + rowH };
    const int editInnerH = ScaleDpi(16);
    const int editInnerY = st.rcEditBox.top + std::max(1, (rowH - editInnerH) / 2);
    const int editPadX = ScaleDpi(6);
    MoveWindow(st.hEditPath, st.rcEditBox.left + editPadX, editInnerY,
               std::max(ScaleDpi(40), editW - editPadX * 2), editInnerH, TRUE);

    MoveWindow(st.hBtnGo, pad + editW + gap, pad, btnGoW, rowH, TRUE);
    MoveWindow(st.hBtnUp, pad + editW + gap + btnGoW + gap, pad, btnUpW, rowH, TRUE);

    const int bodyTop = pad * 2 + rowH;
    const int bottomAreaH = rowH + pad * 2;
    const int bodyH = std::max(ScaleDpi(140), h - bodyTop - bottomAreaH - ScaleDpi(22) - pad);
    const int bodyW = std::max(ScaleDpi(240), w - pad * 2);

    const int treeW = std::max(ScaleDpi(180), (bodyW * 36) / 100);
    const int listX = pad + treeW + gap;
    const int listW = std::max(ScaleDpi(200), bodyW - treeW - gap);

    MoveWindow(st.hTree, pad, bodyTop, treeW, bodyH, TRUE);
    MoveWindow(st.hList, listX, bodyTop, listW, bodyH, TRUE);

    UpdatePickerListColumnWidths(st);

    const int selLblTop = bodyTop + bodyH + ScaleDpi(6);
    MoveWindow(st.hLblSelected, pad, selLblTop, bodyW, ScaleDpi(20), TRUE);

    const int btnTop = h - pad - rowH;
    MoveWindow(st.hBtnCancel, w - pad - ScaleDpi(96), btnTop, ScaleDpi(96), rowH, TRUE);
    MoveWindow(st.hBtnOk, w - pad * 2 - ScaleDpi(96) - btnActionW, btnTop, btnActionW, rowH, TRUE);
    InvalidateRect(st.hDlg, &st.rcEditBox, FALSE);
}

bool HandleEditAutoCompleteKeys(HWND hwnd, UINT uMsg, WPARAM wParam) {
    if (uMsg == WM_KEYDOWN) {
        if (wParam == VK_TAB) {
            const bool shiftDown = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
            if (g_app.hAcPopup && IsWindowVisible(g_app.hAcPopup) && !g_app.acItems.empty()) {
                const int count = static_cast<int>(g_app.acItems.size());
                int sel = static_cast<int>(SendMessageW(g_app.hAcPopup, LB_GETCURSEL, 0, 0));
                if (sel == LB_ERR) {
                    sel = shiftDown ? (count - 1) : 0;
                } else if (shiftDown) {
                    sel = (sel <= 0) ? (count - 1) : (sel - 1);
                } else {
                    sel = (sel + 1 >= count) ? 0 : (sel + 1);
                }
                SendMessageW(g_app.hAcPopup, LB_SETCURSEL, static_cast<WPARAM>(sel), 0);
                SetEditTextPreserveEnd(hwnd, g_app.acItems[static_cast<size_t>(sel)]);
                return true;
            }
            if (!shiftDown) {
                TriggerAsyncAutoComplete(hwnd, true);
                return true;
            }
            return false;
        }
        if (wParam == VK_DOWN) {
            if (g_app.hAcPopup && IsWindowVisible(g_app.hAcPopup) && !g_app.acItems.empty()) {
                int sel = static_cast<int>(SendMessageW(g_app.hAcPopup, LB_GETCURSEL, 0, 0));
                sel = (sel == LB_ERR) ? 0 : std::min<int>(sel + 1, static_cast<int>(g_app.acItems.size()) - 1);
                SendMessageW(g_app.hAcPopup, LB_SETCURSEL, static_cast<WPARAM>(sel), 0);
                return true;
            }
            TriggerAsyncAutoComplete(hwnd, false);
            return true;
        }
        if (wParam == VK_UP) {
            if (g_app.hAcPopup && IsWindowVisible(g_app.hAcPopup) && !g_app.acItems.empty()) {
                int sel = static_cast<int>(SendMessageW(g_app.hAcPopup, LB_GETCURSEL, 0, 0));
                if (sel > 0) {
                    SendMessageW(g_app.hAcPopup, LB_SETCURSEL, static_cast<WPARAM>(sel - 1), 0);
                }
                return true;
            }
        }
        if (wParam == VK_ESCAPE) {
            if (g_app.hAcPopup && IsWindowVisible(g_app.hAcPopup)) {
                HideAutoCompletePopup();
                return true;
            }
        }
    }
    return false;
}

LRESULT CALLBACK PickerEditSubclassProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR dwRefData) {
    (void)uIdSubclass;
    auto* st = reinterpret_cast<FolderPickerState*>(dwRefData);
    if (uMsg == WM_GETDLGCODE) {
        LRESULT code = DefSubclassProc(hwnd, uMsg, wParam, lParam);
        if (lParam != 0) {
            const auto* msg = reinterpret_cast<const MSG*>(lParam);
            if (msg->message == WM_KEYDOWN) {
                if (msg->wParam == VK_RETURN) {
                    return code | DLGC_WANTMESSAGE;
                }
                if (msg->wParam == VK_ESCAPE && g_app.hAcPopup && IsWindowVisible(g_app.hAcPopup)) {
                    return code | DLGC_WANTMESSAGE;
                }
                if (msg->wParam == VK_TAB) {
                    const bool popupVis = g_app.hAcPopup && IsWindowVisible(g_app.hAcPopup);
                    const bool shiftDown = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
                    if (popupVis || (!shiftDown && GetWindowTextLengthW(hwnd) > 0)) {
                        return code | DLGC_WANTTAB;
                    }
                }
            }
        }
        return code;
    }
    if (uMsg == WM_SETFOCUS || uMsg == WM_KILLFOCUS) {
        if (uMsg == WM_KILLFOCUS) {
            POINT pt{};
            GetCursorPos(&pt);
            if (!g_app.hAcPopup || WindowFromPoint(pt) != g_app.hAcPopup) {
                HideAutoCompletePopup();
            }
        }
        if (st && st->hDlg) {
            InvalidateRect(st->hDlg, &st->rcEditBox, FALSE);
        }
    }
    if (HandleEditAutoCompleteKeys(hwnd, uMsg, wParam)) {
        return 0;
    }
    if (uMsg == WM_CHAR && wParam == VK_TAB) {
        return 0; // Suppress system bell on Tab completion
    }
    if (uMsg == WM_TIMER && wParam == TIMER_AUTOCOMPLETE) {
        KillTimer(hwnd, TIMER_AUTOCOMPLETE);
        TriggerAsyncAutoComplete(hwnd, false);
        return 0;
    }
    if (uMsg == WM_KEYDOWN && wParam == VK_RETURN) {
        if (g_app.hAcPopup && IsWindowVisible(g_app.hAcPopup)) {
            const int sel = static_cast<int>(SendMessageW(g_app.hAcPopup, LB_GETCURSEL, 0, 0));
            if (sel != LB_ERR) {
                AcceptAutoCompleteItem(sel);
                return 0;
            }
            HideAutoCompletePopup();
        }
        if (st) {
            PickerPopulate(*st, GetWindowTextStr(hwnd));
        }
        return 0;
    }
    const LRESULT res = DefSubclassProc(hwnd, uMsg, wParam, lParam);
    if ((uMsg == WM_CHAR || uMsg == WM_PASTE || uMsg == WM_CUT || uMsg == WM_CLEAR) && !g_app.acSuppressChange) {
        if (wParam != VK_RETURN && wParam != VK_ESCAPE && wParam != VK_TAB) {
            SetTimer(hwnd, TIMER_AUTOCOMPLETE, 150, nullptr);
        }
    }
    return res;
}

LRESULT CALLBACK PickerListSubclassProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR dwRefData) {
    (void)uIdSubclass;
    auto* st = reinterpret_cast<FolderPickerState*>(dwRefData);
    if (uMsg == WM_NCPAINT) {
        const LRESULT r = DefSubclassProc(hwnd, uMsg, wParam, lParam);
        PaintControlBorder(hwnd);
        return r;
    }
    if (uMsg == WM_NOTIFY && st) {
        const auto* nm = reinterpret_cast<const NMHDR*>(lParam);
        if (nm->hwndFrom == ListView_GetHeader(hwnd) && nm->code == NM_CUSTOMDRAW) {
            return HandleHeaderCustomDraw(nm->hwndFrom, reinterpret_cast<NMLVCUSTOMDRAW*>(lParam), st->sortCol, st->sortAsc);
        }
    }
    if (uMsg == WM_KEYDOWN && st) {
        if (wParam == VK_BACK) {
            PickerNavigateUp(*st);
            return 0;
        }
        if (wParam == VK_RETURN) {
            const int sel = ListView_GetNextItem(hwnd, -1, LVNI_SELECTED);
            if (sel >= 0) {
                PickerActivateItem(*st, sel);
                return 0;
            }
        }
    }
    return DefSubclassProc(hwnd, uMsg, wParam, lParam);
}

LRESULT CALLBACK PickerTreeSubclassProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR /*dwRefData*/) {
    (void)uIdSubclass;
    if (uMsg == WM_NCPAINT) {
        const LRESULT r = DefSubclassProc(hwnd, uMsg, wParam, lParam);
        PaintControlBorder(hwnd);
        return r;
    }
    return DefSubclassProc(hwnd, uMsg, wParam, lParam);
}

void DrawOwnerButton(const DRAWITEMSTRUCT* dis);

LRESULT CALLBACK FolderPickerWndProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    auto* st = reinterpret_cast<FolderPickerState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));

    switch (uMsg) {
    case WM_NCCREATE: {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        return TRUE;
    }
    case WM_SIZE:
        if (st) {
            PickerLayout(*st, LOWORD(lParam), HIWORD(lParam));
        }
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hwnd, &ps);
        if (st) {
            PaintInputBoxFrame(hdc, st->rcEditBox, st->hEditPath);
        }
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_LBUTTONDOWN:
        if (st) {
            POINT pt{ static_cast<SHORT>(LOWORD(lParam)), static_cast<SHORT>(HIWORD(lParam)) };
            if (PtInRect(&st->rcEditBox, pt)) {
                SetFocus(st->hEditPath);
                return 0;
            }
        }
        break;
    case WM_DRAWITEM: {
        const auto* dis = reinterpret_cast<const DRAWITEMSTRUCT*>(lParam);
        if (dis && dis->CtlType == ODT_BUTTON) {
            DrawOwnerButton(dis);
            return TRUE;
        }
        break;
    }
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN: {
        HDC hdc = reinterpret_cast<HDC>(wParam);
        if (g_app.darkMode) {
            SetBkMode(hdc, TRANSPARENT);
            SetBkColor(hdc, DARK_BG_COLOR);
            SetTextColor(hdc, DARK_TEXT_COLOR);
            return reinterpret_cast<LRESULT>(g_app.hBrushDarkBg);
        }
        SetBkMode(hdc, TRANSPARENT);
        SetBkColor(hdc, LIGHT_BG_COLOR);
        SetTextColor(hdc, LIGHT_TEXT_COLOR);
        return reinterpret_cast<LRESULT>(g_app.hBrushLightBg);
    }
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORLISTBOX: {
        HDC hdc = reinterpret_cast<HDC>(wParam);
        if (g_app.darkMode) {
            SetBkColor(hdc, DARK_EDIT_COLOR);
            SetTextColor(hdc, DARK_TEXT_COLOR);
            return reinterpret_cast<LRESULT>(g_app.hBrushDarkEdit);
        }
        SetBkColor(hdc, LIGHT_EDIT_COLOR);
        SetTextColor(hdc, LIGHT_TEXT_COLOR);
        return reinterpret_cast<LRESULT>(g_app.hBrushLightEdit);
    }
    case WM_COMMAND:
        if (!st) break;
        switch (LOWORD(wParam)) {
        case IDC_PK_BTN_GO:
            PickerPopulate(*st, GetWindowTextStr(st->hEditPath));
            return 0;
        case IDC_PK_BTN_UP:
            PickerNavigateUp(*st);
            return 0;
        case IDC_PK_BTN_OK:
        case IDOK:
            PickerAcceptCurrent(*st);
            return 0;
        case IDC_PK_BTN_CANCEL:
        case IDCANCEL:
            st->accepted = false;
            st->running = false;
            return 0;
        }
        break;
    case WM_NOTIFY:
        if (st) {
            const auto* nm = reinterpret_cast<NMHDR*>(lParam);
            if (nm->idFrom == IDC_PK_TREE) {
                if (nm->code == TVN_ITEMEXPANDING) {
                    const auto* nmtv = reinterpret_cast<NMTREEVIEWW*>(lParam);
                    if (nmtv->action == TVE_EXPAND) {
                        ExpandTreeNodeChildren(*st, nmtv->itemNew.hItem);
                    }
                    return 0;
                }
                if (nm->code == TVN_SELCHANGED && !st->syncingTree) {
                    const auto* nmtv = reinterpret_cast<NMTREEVIEWW*>(lParam);
                    auto* data = reinterpret_cast<TreeNodeData*>(nmtv->itemNew.lParam);
                    if (data) {
                        PickerPopulate(*st, data->fullPath, false);
                    }
                    return 0;
                }
                if (nm->code == NM_DBLCLK || nm->code == NM_CLICK) {
                    TVHITTESTINFO ht{};
                    GetCursorPos(&ht.pt);
                    ScreenToClient(st->hTree, &ht.pt);
                    HTREEITEM hHit = TreeView_HitTest(st->hTree, &ht);
                    if (hHit && (ht.flags & (TVHT_ONITEM | TVHT_ONITEMLABEL))) {
                        TVITEMW tvi{};
                        tvi.mask = TVIF_PARAM;
                        tvi.hItem = hHit;
                        if (TreeView_GetItem(st->hTree, &tvi)) {
                            auto* data = reinterpret_cast<TreeNodeData*>(tvi.lParam);
                            if (data && !data->fullPath.empty()) {
                                PickerPopulate(*st, data->fullPath, false);
                            }
                        }
                    }
                    return 0;
                }
            } else if (nm->idFrom == IDC_PK_LIST) {
                if (nm->code == NM_DBLCLK) {
                    const auto* ia = reinterpret_cast<NMITEMACTIVATE*>(lParam);
                    if (ia->iItem >= 0) {
                        PickerActivateItem(*st, ia->iItem);
                    }
                    return 0;
                }
                if (nm->code == LVN_ITEMCHANGED) {
                    PickerUpdateSelectionLabel(*st);
                    return 0;
                }
                if (nm->code == LVN_COLUMNCLICK) {
                    const auto* nmlv = reinterpret_cast<NMLISTVIEW*>(lParam);
                    if (st->sortCol == nmlv->iSubItem) {
                        st->sortAsc = !st->sortAsc;
                    } else {
                        st->sortCol = nmlv->iSubItem;
                        // Default Date Modified column click to newest-first
                        st->sortAsc = (st->sortCol != 1);
                    }
                    g_app.pickerSortCol = st->sortCol;
                    g_app.pickerSortAsc = st->sortAsc;
                    SortPickerEntries(*st);
                    RefreshPickerListItems(*st);
                    InvalidateRect(ListView_GetHeader(st->hList), nullptr, FALSE);
                    return 0;
                }
                if (nm->code == NM_CUSTOMDRAW) {
                    auto* cd = reinterpret_cast<NMLVCUSTOMDRAW*>(lParam);
                    if (cd->nmcd.dwDrawStage == CDDS_PREPAINT) {
                        return CDRF_NOTIFYITEMDRAW;
                    }
                    if (cd->nmcd.dwDrawStage == CDDS_ITEMPREPAINT) {
                        const bool dark = g_app.darkMode;
                        const size_t row = static_cast<size_t>(cd->nmcd.dwItemSpec);
                        const bool sel = (ListView_GetItemState(st->hList, static_cast<int>(row), LVIS_SELECTED) & LVIS_SELECTED) != 0;
                        if (sel) {
                            cd->clrTextBk = dark ? DARK_SEL_COLOR : LIGHT_SEL_COLOR;
                            cd->clrText = dark ? DARK_TEXT_COLOR : LIGHT_TEXT_COLOR;
                        } else {
                            cd->clrTextBk = dark
                                ? (((row % 2) == 0) ? DARK_BG_COLOR : DARK_ROW_ALT_COLOR)
                                : (((row % 2) == 0) ? LIGHT_SURFACE_COLOR : LIGHT_ROW_ALT_COLOR);
                            cd->clrText = dark ? DARK_TEXT_COLOR : LIGHT_TEXT_COLOR;
                        }
                        return CDRF_NEWFONT;
                    }
                }
            }
        }
        break;
    case WM_CLOSE:
        if (st) {
            st->accepted = false;
            st->running = false;
        }
        return 0;
    }
    return DefWindowProcW(hwnd, uMsg, wParam, lParam);
}

bool ShowCustomFolderPicker(HWND hOwner, const std::wstring& initialDir, std::wstring& outDir) {
    HideAutoCompletePopup();
    const LangStrings& tr = Tr();
    FolderPickerState st;
    st.hOwner = hOwner;
    st.sortCol = g_app.pickerSortCol;
    st.sortAsc = g_app.pickerSortAsc;

    const int dlgW = ScaleDpi(820);
    const int dlgH = ScaleDpi(520);
    RECT ownerRc{};
    GetWindowRect(hOwner, &ownerRc);
    const int x = ownerRc.left + (ownerRc.right - ownerRc.left - dlgW) / 2;
    const int y = ownerRc.top + (ownerRc.bottom - ownerRc.top - dlgH) / 2;

    st.hDlg = CreateWindowExW(
        WS_EX_DLGMODALFRAME,
        PICKER_WND_CLASS,
        tr.pkTitle,
        WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | WS_VISIBLE | WS_CLIPCHILDREN,
        x, y, dlgW, dlgH,
        hOwner, nullptr, g_app.hInst, &st);

    if (!st.hDlg) return false;

    st.hEditPath = CreateWindowExW(0, L"EDIT", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
        0, 0, 100, 16, st.hDlg, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_PK_EDIT_PATH)), g_app.hInst, nullptr);
    st.hBtnGo = CreateWindowExW(0, L"BUTTON", tr.pkGo,
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        0, 0, 50, 24, st.hDlg, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_PK_BTN_GO)), g_app.hInst, nullptr);
    st.hBtnUp = CreateWindowExW(0, L"BUTTON", tr.pkUp,
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        0, 0, 70, 24, st.hDlg, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_PK_BTN_UP)), g_app.hInst, nullptr);

    st.hTree = CreateWindowExW(0, WC_TREEVIEWW, L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_BORDER | TVS_HASBUTTONS | TVS_HASLINES | TVS_LINESATROOT | TVS_SHOWSELALWAYS,
        0, 0, 220, 260, st.hDlg, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_PK_TREE)), g_app.hInst, nullptr);

    st.hList = CreateWindowExW(0, WC_LISTVIEWW, L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_BORDER | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS,
        0, 0, 320, 260, st.hDlg, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_PK_LIST)), g_app.hInst, nullptr);
    ListView_SetExtendedListViewStyle(st.hList, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);

    LVCOLUMNW col{};
    col.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT;
    col.fmt = LVCFMT_LEFT;
    col.pszText = const_cast<LPWSTR>(tr.pkColName);
    col.cx = ScaleDpi(210);
    ListView_InsertColumn(st.hList, 0, &col);
    col.fmt = LVCFMT_CENTER;
    col.pszText = const_cast<LPWSTR>(tr.pkColDate);
    col.cx = ScaleDpi(130);
    ListView_InsertColumn(st.hList, 1, &col);
    col.fmt = LVCFMT_LEFT;
    col.pszText = const_cast<LPWSTR>(tr.pkColType);
    col.cx = ScaleDpi(115);
    ListView_InsertColumn(st.hList, 2, &col);

    st.hLblSelected = CreateWindowExW(0, L"STATIC", tr.pkSelectedPrefix,
        WS_CHILD | WS_VISIBLE | SS_ENDELLIPSIS,
        0, 0, 200, 20, st.hDlg, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_PK_LBL_SELECTED)), g_app.hInst, nullptr);

    st.hBtnOk = CreateWindowExW(0, L"BUTTON", tr.pkBtnSelect,
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        0, 0, 130, 26, st.hDlg, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_PK_BTN_OK)), g_app.hInst, nullptr);
    st.hBtnCancel = CreateWindowExW(0, L"BUTTON", tr.pkBtnCancel,
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        0, 0, 96, 26, st.hDlg, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_PK_BTN_CANCEL)), g_app.hInst, nullptr);

    for (HWND hCtrl : { st.hEditPath, st.hBtnGo, st.hBtnUp, st.hTree, st.hList, st.hLblSelected, st.hBtnOk, st.hBtnCancel }) {
        SendMessageW(hCtrl, WM_SETFONT, reinterpret_cast<WPARAM>(g_app.hFont), TRUE);
    }

    SetClassLongPtrW(
        st.hDlg, GCLP_HBRBACKGROUND,
        reinterpret_cast<LONG_PTR>(g_app.darkMode ? g_app.hBrushDarkBg : g_app.hBrushLightBg));
    ApplyDwmDarkTitleBar(st.hDlg, g_app.darkMode);
    SetControlFlatBorder(st.hTree);
    ApplyUxTheme(st.hTree, g_app.darkMode ? L"DarkMode_Explorer" : L"Explorer", nullptr);
    TreeView_SetBkColor(st.hTree, g_app.darkMode ? DARK_BG_COLOR : LIGHT_SURFACE_COLOR);
    TreeView_SetTextColor(st.hTree, g_app.darkMode ? DARK_TEXT_COLOR : LIGHT_TEXT_COLOR);
    TreeView_SetLineColor(st.hTree, g_app.darkMode ? DARK_BORDER_COLOR : LIGHT_BORDER_COLOR);
    ApplyListViewTheme(st.hList, g_app.darkMode);

    SetWindowSubclass(st.hEditPath, PickerEditSubclassProc, 1, reinterpret_cast<DWORD_PTR>(&st));
    SetWindowSubclass(st.hList, PickerListSubclassProc, 1, reinterpret_cast<DWORD_PTR>(&st));
    if (HWND hHdr = ListView_GetHeader(st.hList)) {
        SetWindowSubclass(hHdr, HeaderSubclassProc, 1, 0);
    }
    SetWindowSubclass(st.hTree, PickerTreeSubclassProc, 1, 0);
    for (HWND btn : { st.hBtnGo, st.hBtnUp, st.hBtnOk, st.hBtnCancel }) {
        SetWindowSubclass(btn, OwnerButtonSubclassProc, 1, 0);
    }

    RECT rc{};
    GetClientRect(st.hDlg, &rc);
    PickerLayout(st, rc.right - rc.left, rc.bottom - rc.top);

    PopulateTreeDrives(st);
    const std::wstring startDir = FindDeepestExistingDir(initialDir);
    PickerPopulate(st, startDir);

    if (g_app.hAcPopup) {
        SetWindowLongPtrW(g_app.hAcPopup, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(st.hDlg));
    }
    EnableWindow(hOwner, FALSE);
    SetFocus(st.hTree);

    MSG msg{};
    while (st.running && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(st.hDlg, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    if (msg.message == WM_QUIT) {
        PostQuitMessage(static_cast<int>(msg.wParam));
    }

    HideAutoCompletePopup();
    if (g_app.hAcPopup) {
        SetWindowLongPtrW(g_app.hAcPopup, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(hOwner));
    }
    RemoveWindowSubclass(st.hEditPath, PickerEditSubclassProc, 1);
    RemoveWindowSubclass(st.hList, PickerListSubclassProc, 1);
    RemoveWindowSubclass(st.hTree, PickerTreeSubclassProc, 1);
    for (HWND btn : { st.hBtnGo, st.hBtnUp, st.hBtnOk, st.hBtnCancel }) {
        RemoveWindowSubclass(btn, OwnerButtonSubclassProc, 1);
    }

    EnableWindow(hOwner, TRUE);
    SetForegroundWindow(hOwner);
    DestroyWindow(st.hDlg);

    if (st.accepted) {
        outDir = st.selectedResult;
        return true;
    }
    return false;
}

// -----------------------------------------------------------------------------
// Main Window Logic: Filtering, Sorting, Extension Bar, Custom Draw, i18n
// -----------------------------------------------------------------------------
const wchar_t* ActionToText(SyncAction act) {
    switch (act) {
    case SyncAction::CopyL2R:     return L"->";
    case SyncAction::CopyR2L:     return L"<-";
    case SyncAction::Conflict:    return L"!=";
    case SyncAction::Equal:       return L"=";
    case SyncAction::DeleteRight: return L"X";
    case SyncAction::Ignore:      return Tr().actionIgnore;
    default:                      return L"";
    }
}

void UpdateStatusLabel() {
    const LangStrings& tr = Tr();
    size_t identCount = 0;
    size_t diffCount = 0;
    size_t leftOnlyCount = 0;
    size_t rightOnlyCount = 0;

    for (const auto& item : g_app.allItems) {
        if (item.hasLeft && !item.hasRight) {
            ++leftOnlyCount;
        } else if (!item.hasLeft && item.hasRight) {
            ++rightOnlyCount;
        } else if (item.state == CompareState::Identical) {
            ++identCount;
        } else {
            ++diffCount;
        }
    }

    size_t selectedSyncCount = 0;
    for (size_t idx : g_app.filteredIndices) {
        const SyncAction act = g_app.allItems[idx].action;
        if (act == SyncAction::CopyL2R || act == SyncAction::CopyR2L || act == SyncAction::DeleteRight) {
            ++selectedSyncCount;
        }
    }

    std::wstring statusText;
    if (g_app.allItems.empty() && g_app.lastScanMs == 0 && !g_app.currentLeftMissing && !g_app.currentRightMissing) {
        statusText = tr.statusReadyIdle;
    } else {
        wchar_t buf[512]{};
        _snwprintf_s(
            buf, _countof(buf), _TRUNCATE,
            tr.statusSummaryFmt,
            g_app.allItems.size(),
            static_cast<unsigned long long>(g_app.lastScanMs),
            identCount,
            diffCount,
            leftOnlyCount,
            rightOnlyCount,
            g_app.filteredIndices.size(),
            selectedSyncCount);
        statusText = buf;
        if (g_app.currentLeftMissing || g_app.currentRightMissing) {
            statusText += tr.statusMissingTargetHint;
        }
    }
    SetWindowTextW(g_app.hStatusLabel, statusText.c_str());
}

void SortFilteredIndices() {
    const int col = g_app.sortCol;
    const bool asc = g_app.sortAsc;

    std::sort(g_app.filteredIndices.begin(), g_app.filteredIndices.end(), [&](size_t ia, size_t ib) {
        const CompareItem& a = g_app.allItems[ia];
        const CompareItem& b = g_app.allItems[ib];
        int cmp = 0;

        switch (col) {
        case 0:
            cmp = CompareOrdinalCI(a.leftName.empty() ? a.displayName : a.leftName,
                                   b.leftName.empty() ? b.displayName : b.leftName);
            break;
        case 1:
            if (a.hasLeft != b.hasLeft) cmp = a.hasLeft ? 1 : -1;
            else cmp = (a.leftSize < b.leftSize) ? -1 : (a.leftSize > b.leftSize ? 1 : 0);
            break;
        case 2:
            if (a.hasLeft != b.hasLeft) cmp = a.hasLeft ? 1 : -1;
            else {
                const uint64_t ta = FileTimeToUInt64(a.leftWrite);
                const uint64_t tb = FileTimeToUInt64(b.leftWrite);
                cmp = (ta < tb) ? -1 : (ta > tb ? 1 : 0);
            }
            break;
        case 3:
            cmp = static_cast<int>(a.action) - static_cast<int>(b.action);
            break;
        case 4:
            if (a.hasRight != b.hasRight) cmp = a.hasRight ? 1 : -1;
            else {
                const uint64_t ta = FileTimeToUInt64(a.rightWrite);
                const uint64_t tb = FileTimeToUInt64(b.rightWrite);
                cmp = (ta < tb) ? -1 : (ta > tb ? 1 : 0);
            }
            break;
        case 5:
            if (a.hasRight != b.hasRight) cmp = a.hasRight ? 1 : -1;
            else cmp = (a.rightSize < b.rightSize) ? -1 : (a.rightSize > b.rightSize ? 1 : 0);
            break;
        case 6:
            cmp = CompareOrdinalCI(a.rightName.empty() ? a.displayName : a.rightName,
                                   b.rightName.empty() ? b.displayName : b.rightName);
            break;
        }

        if (cmp == 0) {
            cmp = CompareOrdinalCI(a.displayName, b.displayName);
        }
        return asc ? (cmp < 0) : (cmp > 0);
    });
}

void UpdateMainListColumnWidths() {
    if (!g_app.hListView) return;
    RECT cli{};
    GetClientRect(g_app.hListView, &cli);
    const int clientW = cli.right - cli.left;
    if (clientW <= 0) return;

    const int actionW = ScaleDpi(68);
    const int dateW = ScaleDpi(130);
    const int sizeW = ScaleDpi(95);
    const int fixedW = actionW + dateW * 2 + sizeW * 2;
    const int availNameW = clientW - fixedW;
    const int minNameW = ScaleDpi(120);
    const int leftNameW = std::max(minNameW, availNameW / 2);
    const int rightNameW = std::max(minNameW, clientW - fixedW - leftNameW);

    ListView_SetColumnWidth(g_app.hListView, 0, leftNameW);
    ListView_SetColumnWidth(g_app.hListView, 1, sizeW);
    ListView_SetColumnWidth(g_app.hListView, 2, dateW);
    ListView_SetColumnWidth(g_app.hListView, 3, actionW);
    ListView_SetColumnWidth(g_app.hListView, 4, dateW);
    ListView_SetColumnWidth(g_app.hListView, 5, sizeW);
    ListView_SetColumnWidth(g_app.hListView, 6, rightNameW);

    if (HWND hHdr = ListView_GetHeader(g_app.hListView)) {
        InvalidateRect(hHdr, nullptr, FALSE);
    }
}

void ApplyFilters() {
    const bool showL2R = g_app.showL2R;
    const bool showEq = g_app.showEq;
    const bool showDiff = g_app.showDiff;
    const bool showR2L = g_app.showR2L;
    const bool showDups = g_app.showDups;
    const bool showSingles = g_app.showSingles;
    const bool allExts = g_app.extAll;

    std::set<std::wstring> activeExts;
    if (!allExts) {
        for (const auto& eb : g_app.extButtons) {
            if (eb.checked) {
                activeExts.insert(eb.extKey);
            }
        }
    }

    g_app.filteredIndices.clear();
    g_app.filteredIndices.reserve(g_app.allItems.size());

    for (size_t i = 0; i < g_app.allItems.size(); ++i) {
        const CompareItem& item = g_app.allItems[i];

        if (item.isSingle()) {
            if (!showSingles) continue;
        } else {
            if (!showDups) continue;
        }

        bool statePass = false;
        switch (item.state) {
        case CompareState::LeftToRight: statePass = showL2R; break;
        case CompareState::Identical:   statePass = showEq; break;
        case CompareState::Conflict:    statePass = showDiff; break;
        case CompareState::RightToLeft: statePass = showR2L; break;
        }
        if (!statePass) continue;

        if (!allExts) {
            if (activeExts.find(item.ext) == activeExts.end()) {
                continue;
            }
        }

        g_app.filteredIndices.push_back(i);
    }

    SortFilteredIndices();
    ListView_SetItemCountEx(g_app.hListView, static_cast<int>(g_app.filteredIndices.size()), LVSICF_NOSCROLL);
    UpdateMainListColumnWidths();
    InvalidateRect(g_app.hListView, nullptr, FALSE);
    UpdateStatusLabel();
}

void RecomputeAsymmetricActions() {
    const bool asymmetric = g_app.optAsymmetric;
    for (auto& item : g_app.allItems) {
        if (!item.manualOverride) {
            item.action = ComputeDefaultAction(item, asymmetric);
        } else if (item.action == SyncAction::DeleteRight && !asymmetric) {
            item.action = SyncAction::CopyR2L;
        } else if (item.action == SyncAction::CopyR2L && !item.hasLeft && asymmetric) {
            item.action = SyncAction::DeleteRight;
        }
    }
    InvalidateRect(g_app.hListView, nullptr, FALSE);
    UpdateStatusLabel();
}

int MeasureButtonWidth(const std::wstring& text, int minW, bool useBold = false, int extraPad = 0) {
    HDC hdc = GetDC(g_app.hMain);
    HGDIOBJ oldFont = SelectObject(hdc, (useBold && g_app.hFontBold) ? g_app.hFontBold : g_app.hFont);
    SIZE sz{};
    GetTextExtentPoint32W(hdc, text.c_str(), static_cast<int>(text.size()), &sz);
    SelectObject(hdc, oldFont);
    ReleaseDC(g_app.hMain, hdc);
    return std::max(minW, static_cast<int>(sz.cx) + ScaleDpi(16) + extraPad);
}

void LayoutControls() {
    if (!g_app.hMain) return;
    RECT rc{};
    GetClientRect(g_app.hMain, &rc);
    const int w = rc.right - rc.left;
    const int h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0) return;

    const int pad = ScaleDpi(10);
    const int gap = ScaleDpi(6);

    // Row 1: Left path + Browse + Swap + Right path + Browse (centered single-line edits inside custom frames)
    const int row1Y = pad;
    const int row1H = ScaleDpi(24);
    const int browseW = ScaleDpi(34);
    const int swapW = ScaleDpi(36);
    const int availPathW = std::max(ScaleDpi(180), w - pad * 2 - browseW * 2 - swapW - gap * 4);
    const int leftEditW = availPathW / 2;
    const int rightEditW = availPathW - leftEditW;
    const int editInnerH = ScaleDpi(16);
    const int editInnerY = row1Y + std::max(1, (row1H - editInnerH) / 2);
    const int editPadX = ScaleDpi(7);

    if (g_app.rcEditLeftBox.right > g_app.rcEditLeftBox.left) {
        InvalidateRect(g_app.hMain, &g_app.rcEditLeftBox, TRUE);
    }
    if (g_app.rcEditRightBox.right > g_app.rcEditRightBox.left) {
        InvalidateRect(g_app.hMain, &g_app.rcEditRightBox, TRUE);
    }

    int x = pad;
    g_app.rcEditLeftBox = RECT{ x, row1Y, x + leftEditW, row1Y + row1H };
    MoveWindow(g_app.hEditLeft, x + editPadX, editInnerY, std::max(ScaleDpi(40), leftEditW - editPadX * 2), editInnerH, TRUE);
    x += leftEditW + gap;
    MoveWindow(g_app.hBtnBrowseLeft, x, row1Y, browseW, row1H, TRUE);
    x += browseW + gap;
    MoveWindow(g_app.hBtnSwap, x, row1Y, swapW, row1H, TRUE);
    x += swapW + gap;
    g_app.rcEditRightBox = RECT{ x, row1Y, x + rightEditW, row1Y + row1H };
    MoveWindow(g_app.hEditRight, x + editPadX, editInnerY, std::max(ScaleDpi(40), rightEditW - editPadX * 2), editInnerH, TRUE);
    x += rightEditW + gap;
    MoveWindow(g_app.hBtnBrowseRight, x, row1Y, browseW, row1H, TRUE);

    // Row 2: Single-row 38px GNOME-style icon toolbar
    // [Compare (F5)] | [L->R R->L] | [Diff Eq] | [Dups Singles] | [Subdirs Asym]   |   [Sync Pause Cancel]
    const int row2Y = row1Y + row1H + ScaleDpi(8);
    const int row2H = ScaleDpi(38);
    const int sqW = ScaleDpi(38);
    const int pairGap = ScaleDpi(4);
    const int grpGap = ScaleDpi(14);
    const int iconTextPad = ScaleDpi(26);

    const int cmpW = MeasureButtonWidth(Tr().btnCompare, ScaleDpi(126), true, iconTextPad);
    const int syncW = MeasureButtonWidth(Tr().btnSync, ScaleDpi(114), true, iconTextPad);

    int tx = pad;
    MoveWindow(g_app.hBtnCompare, tx, row2Y, cmpW, row2H, TRUE);
    tx += cmpW;
    g_app.toolbarDividerX[0] = tx + grpGap / 2;
    tx += grpGap;

    MoveWindow(g_app.hBtnShowL2R, tx, row2Y, sqW, row2H, TRUE);
    tx += sqW + pairGap;
    MoveWindow(g_app.hBtnShowR2L, tx, row2Y, sqW, row2H, TRUE);
    tx += sqW;
    g_app.toolbarDividerX[1] = tx + grpGap / 2;
    tx += grpGap;

    MoveWindow(g_app.hBtnShowDiff, tx, row2Y, sqW, row2H, TRUE);
    tx += sqW + pairGap;
    MoveWindow(g_app.hBtnShowEq, tx, row2Y, sqW, row2H, TRUE);
    tx += sqW;
    g_app.toolbarDividerX[2] = tx + grpGap / 2;
    tx += grpGap;

    MoveWindow(g_app.hBtnShowDups, tx, row2Y, sqW, row2H, TRUE);
    tx += sqW + pairGap;
    MoveWindow(g_app.hBtnShowSingles, tx, row2Y, sqW, row2H, TRUE);
    tx += sqW;
    g_app.toolbarDividerX[3] = tx + grpGap / 2;
    tx += grpGap;

    MoveWindow(g_app.hChkSubdirs, tx, row2Y, sqW, row2H, TRUE);
    tx += sqW + pairGap;
    MoveWindow(g_app.hChkAsymmetric, tx, row2Y, sqW, row2H, TRUE);
    tx += sqW;

    const int rightGroupW = syncW + pairGap + sqW + pairGap + sqW;
    const int rightX = std::max(tx + grpGap, w - pad - rightGroupW);
    g_app.toolbarDividerX[4] = rightX - grpGap / 2;

    MoveWindow(g_app.hBtnSync, rightX, row2Y, syncW, row2H, TRUE);
    MoveWindow(g_app.hBtnPause, rightX + syncW + pairGap, row2Y, sqW, row2H, TRUE);
    MoveWindow(g_app.hBtnCancel, rightX + syncW + pairGap + sqW + pairGap, row2Y, sqW, row2H, TRUE);

    g_app.toolbarDividerTop = row2Y + ScaleDpi(7);
    g_app.toolbarDividerBottom = row2Y + row2H - ScaleDpi(7);
    RECT toolbarBand{ 0, row2Y, w, row2Y + row2H };
    InvalidateRect(g_app.hMain, &toolbarBand, TRUE);

    // Row 3: Extension bar aligned with toolbar margins
    const int row3Y = row2Y + row2H + ScaleDpi(8);
    const int extBtnH = ScaleDpi(22);
    const int extGapX = ScaleDpi(4);
    const int extGapY = ScaleDpi(4);

    const int lblExtW = ScaleDpi(78);
    MoveWindow(g_app.hLblExt, pad, row3Y + ScaleDpi(1), lblExtW, extBtnH, TRUE);

    int curX = pad + lblExtW + extGapX;
    int curY = row3Y;
    const int maxX = w - pad;

    const int allBtnW = MeasureButtonWidth(Tr().btnExtAll, ScaleDpi(54));
    if (curX + allBtnW > maxX) {
        curX = pad;
        curY += extBtnH + extGapY;
    }
    MoveWindow(g_app.hBtnExtAll, curX, curY, allBtnW, extBtnH, TRUE);
    curX += allBtnW + extGapX;

    for (const auto& eb : g_app.extButtons) {
        if (curX + eb.width > maxX && curX > pad) {
            curX = pad;
            curY += extBtnH + extGapY;
        }
        MoveWindow(eb.hwnd, curX, curY, eb.width, extBtnH, TRUE);
        curX += eb.width + extGapX;
    }

    const int extBarBottom = curY + extBtnH;

    // Bottom status bar & progress indicator
    const int bottomH = ScaleDpi(24);
    const int bottomY = h - pad - bottomH;
    const int progW = ScaleDpi(240);
    MoveWindow(g_app.hProgress, w - pad - progW, bottomY + ScaleDpi(1), progW, bottomH - ScaleDpi(2), TRUE);
    MoveWindow(g_app.hStatusLabel, pad, bottomY, std::max(ScaleDpi(150), w - pad * 3 - progW), bottomH, TRUE);

    const int listY = extBarBottom + ScaleDpi(8);
    const int listH = std::max(ScaleDpi(100), bottomY - ScaleDpi(10) - listY);
    const int listW = std::max(ScaleDpi(200), w - pad * 2);
    MoveWindow(g_app.hListView, pad, listY, listW, listH, TRUE);

    UpdateMainListColumnWidths();

    InvalidateRect(g_app.hMain, &g_app.rcEditLeftBox, FALSE);
    InvalidateRect(g_app.hMain, &g_app.rcEditRightBox, FALSE);
}

void RebuildExtensionBar(const std::vector<std::wstring>& uniqueExts) {
    for (const auto& eb : g_app.extButtons) {
        if (eb.hwnd) {
            DestroyWindow(eb.hwnd);
        }
    }
    g_app.extButtons.clear();

    g_app.extAll = true;
    InvalidateRect(g_app.hBtnExtAll, nullptr, FALSE);
    const LangStrings& tr = Tr();

    for (size_t i = 0; i < uniqueExts.size(); ++i) {
        ExtButton eb;
        eb.extKey = uniqueExts[i];
        eb.label = eb.extKey.empty() ? tr.btnNoExt : eb.extKey;
        eb.id = IDC_EXT_BASE + static_cast<int>(i);
        eb.width = MeasureButtonWidth(eb.label, ScaleDpi(44));
        eb.checked = false;

        eb.hwnd = CreateWindowExW(
            0, L"BUTTON", eb.label.c_str(),
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
            0, 0, eb.width, ScaleDpi(22),
            g_app.hMain,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(eb.id)),
            g_app.hInst, nullptr);
        SendMessageW(eb.hwnd, WM_SETFONT, reinterpret_cast<WPARAM>(g_app.hFont), TRUE);
        SetWindowSubclass(eb.hwnd, OwnerButtonSubclassProc, 1, 0);
        g_app.extButtons.push_back(std::move(eb));
    }

    LayoutControls();
    InvalidateRect(g_app.hMain, nullptr, TRUE);
}

void CycleRowAction(int rowIdx) {
    if (rowIdx < 0 || static_cast<size_t>(rowIdx) >= g_app.filteredIndices.size()) return;
    CompareItem& item = g_app.allItems[g_app.filteredIndices[static_cast<size_t>(rowIdx)]];
    const bool asymmetric = g_app.optAsymmetric;

    item.manualOverride = true;
    if (item.hasLeft && item.hasRight) {
        switch (item.action) {
        case SyncAction::CopyL2R: item.action = SyncAction::CopyR2L; break;
        case SyncAction::CopyR2L: item.action = SyncAction::Ignore;  break;
        default:                  item.action = SyncAction::CopyL2R; break;
        }
    } else if (item.hasLeft && !item.hasRight) {
        item.action = (item.action == SyncAction::CopyL2R) ? SyncAction::Ignore : SyncAction::CopyL2R;
    } else if (!item.hasLeft && item.hasRight) {
        if (asymmetric) {
            item.action = (item.action == SyncAction::DeleteRight) ? SyncAction::Ignore : SyncAction::DeleteRight;
        } else {
            item.action = (item.action == SyncAction::CopyR2L) ? SyncAction::Ignore : SyncAction::CopyR2L;
        }
    }

    ListView_RedrawItems(g_app.hListView, rowIdx, rowIdx);
}

void SetUiBusy(bool busy, bool canCancel) {
    const BOOL en = busy ? FALSE : TRUE;
    EnableWindow(g_app.hEditLeft, en);
    EnableWindow(g_app.hBtnBrowseLeft, en);
    EnableWindow(g_app.hBtnSwap, en);
    EnableWindow(g_app.hEditRight, en);
    EnableWindow(g_app.hBtnBrowseRight, en);
    EnableWindow(g_app.hBtnCompare, en);
    EnableWindow(g_app.hChkSubdirs, en);
    EnableWindow(g_app.hChkAsymmetric, en);
    EnableWindow(g_app.hBtnShowL2R, en);
    EnableWindow(g_app.hBtnShowEq, en);
    EnableWindow(g_app.hBtnShowDiff, en);
    EnableWindow(g_app.hBtnShowR2L, en);
    EnableWindow(g_app.hBtnShowDups, en);
    EnableWindow(g_app.hBtnShowSingles, en);
    EnableWindow(g_app.hBtnSync, en);
    EnableWindow(g_app.hBtnExtAll, en);
    for (const auto& eb : g_app.extButtons) {
        EnableWindow(eb.hwnd, en);
    }

    const bool syncing = g_app.isSyncing.load();
    if (!busy || !syncing) {
        g_app.isPaused.store(false);
        UpdateToolTipText(g_app.hToolTip, g_app.hBtnPause, Tr().tipPause);
    }
    EnableWindow(g_app.hBtnPause, (busy && syncing) ? TRUE : FALSE);
    EnableWindow(g_app.hBtnCancel, (busy && canCancel) ? TRUE : FALSE);
    InvalidateRect(g_app.hBtnPause, nullptr, FALSE);
    InvalidateRect(g_app.hBtnCancel, nullptr, FALSE);
}

// -----------------------------------------------------------------------------
// Asynchronous Compare & 4-Thread VPN-Optimized Safe Staging Sync Engine
// -----------------------------------------------------------------------------
void StartCompare() {
    if (g_app.isScanning.load() || g_app.isSyncing.load()) return;
    HideAutoCompletePopup();

    const LangStrings& tr = Tr();
    const std::wstring leftDir = TrimPath(GetWindowTextStr(g_app.hEditLeft));
    const std::wstring rightDir = TrimPath(GetWindowTextStr(g_app.hEditRight));

    g_app.acSuppressChange = true;
    SetWindowTextW(g_app.hEditLeft, leftDir.c_str());
    SetWindowTextW(g_app.hEditRight, rightDir.c_str());
    g_app.acSuppressChange = false;

    if (leftDir.empty() || rightDir.empty()) {
        MessageBoxW(g_app.hMain, tr.msgEnterBothDirs, L"TwinDisk", MB_ICONINFORMATION | MB_OK);
        return;
    }

    if (CompareOrdinalCI(leftDir, rightDir) == 0) {
        MessageBoxW(g_app.hMain, tr.msgSameDirs, L"TwinDisk", MB_ICONWARNING | MB_OK);
        return;
    }

    g_app.currentLeftDir = leftDir;
    g_app.currentRightDir = rightDir;
    SaveUserPreferences();

    const bool recursive = g_app.optSubdirs;
    const bool asymmetric = g_app.optAsymmetric;
    const Lang activeLang = g_app.lang;

    if (g_app.workerThread.joinable()) {
        g_app.workerThread.join();
    }

    g_app.scanFilesCount.store(0, std::memory_order_relaxed);
    g_app.scanDirsCount.store(0, std::memory_order_relaxed);
    g_app.cancelScan.store(false, std::memory_order_relaxed);
    g_app.scanStartTick = GetTickCount64();
    g_app.scanMarqueeActive = true;
    g_app.scanMarqueePos = 0;
    g_app.progressOverlayText = L"0.0s";
    g_app.isScanning.store(true);

    SetUiBusy(true, true);
    wchar_t initBuf[128]{};
    swprintf_s(initBuf, tr.statusScanningFmt, 0.0, size_t{0}, size_t{0});
    SetWindowTextW(g_app.hStatusLabel, initBuf);
    SendMessageW(g_app.hProgress, PBM_SETRANGE32, 0, 1000);
    SendMessageW(g_app.hProgress, PBM_SETPOS, 0, 0);
    InvalidateRect(g_app.hProgress, nullptr, FALSE);
    SetTimer(g_app.hMain, TIMER_SCAN_UI, 100, nullptr);

    HWND hMain = g_app.hMain;
    g_app.workerThread = std::thread([hMain, leftDir, rightDir, recursive, asymmetric, activeLang]() {
        auto res = ExecuteParallelScanAndCompare(leftDir, rightDir, recursive, asymmetric, activeLang);
        PostMessageW(hMain, WM_APP_SCAN_DONE, 0, reinterpret_cast<LPARAM>(res.release()));
    });
}

void WaitIfSyncPaused() {
    if (!g_app.isPaused.load(std::memory_order_relaxed)) return;
    std::unique_lock<std::mutex> lk(g_app.syncPauseMutex);
    g_app.syncPauseCv.wait(lk, []() {
        return !g_app.isPaused.load(std::memory_order_relaxed) || g_app.cancelSync.load(std::memory_order_relaxed);
    });
}

inline bool IsLockError(DWORD err) {
    return err == ERROR_SHARING_VIOLATION || err == ERROR_ACCESS_DENIED || err == ERROR_LOCK_VIOLATION;
}

inline bool IsTransientNetworkError(DWORD err) {
    return err == ERROR_NETNAME_DELETED ||
           err == ERROR_BAD_NET_RESP ||
           err == ERROR_UNEXP_NET_ERR ||
           err == ERROR_SEM_TIMEOUT ||
           err == ERROR_NETWORK_BUSY ||
           err == ERROR_VC_DISCONNECTED ||
           err == ERROR_DEV_NOT_EXIST ||
           err == ERROR_BAD_NETPATH;
}

inline void RollbackSyncBytes(uint64_t rollback) {
    if (rollback == 0) return;
    uint64_t cur = g_app.syncBytesDone.load(std::memory_order_relaxed);
    while (cur >= rollback && !g_app.syncBytesDone.compare_exchange_weak(cur, cur - rollback, std::memory_order_relaxed)) {
    }
}

struct SyncSessionCache {
    std::mutex mtx;
    std::unordered_set<std::wstring> verifiedDirs;
    std::unordered_map<wchar_t, std::pair<UINT, std::wstring>> driveCache;

    std::wstring ToLowerKey(const std::wstring& s) const {
        std::wstring out = s;
        for (wchar_t& ch : out) {
            ch = static_cast<wchar_t>(std::towlower(ch));
        }
        return out;
    }

    std::pair<UINT, std::wstring> GetDriveInfo(wchar_t letter) {
        const wchar_t key = static_cast<wchar_t>(std::towlower(letter));
        {
            std::lock_guard<std::mutex> lk(mtx);
            auto it = driveCache.find(key);
            if (it != driveCache.end()) return it->second;
        }
        wchar_t root[4] = { letter, L':', L'\\', L'\0' };
        const UINT drvType = GetDriveTypeW(root);
        std::wstring uncRoot;
        if (drvType == DRIVE_REMOTE) {
            wchar_t uncBuf[MAX_PATH * 2]{};
            DWORD uncSize = static_cast<DWORD>(_countof(uncBuf));
            wchar_t drv[3] = { letter, L':', L'\0' };
            if (WNetGetConnectionW(drv, uncBuf, &uncSize) == NO_ERROR && uncBuf[0] == L'\\' && uncBuf[1] == L'\\') {
                uncRoot = uncBuf;
            }
        }
        const auto info = std::make_pair(drvType, std::move(uncRoot));
        {
            std::lock_guard<std::mutex> lk(mtx);
            driveCache.emplace(key, info);
        }
        return info;
    }

    bool IsRemotePath(const std::wstring& path) {
        if (path.size() >= 2 && path[0] == L'\\' && path[1] == L'\\' && path[2] != L'?') {
            return true;
        }
        if (path.size() >= 2 && std::iswalpha(path[0]) && path[1] == L':') {
            return GetDriveInfo(path[0]).first == DRIVE_REMOTE;
        }
        return false;
    }

    std::wstring ResolveLongPath(const std::wstring& path) {
        if (path.empty()) return path;
        if (path.size() >= 4 && path[0] == L'\\' && path[1] == L'\\' && path[2] == L'?' && path[3] == L'\\') {
            return path;
        }
        if (path.size() >= 2 && path[0] == L'\\' && path[1] == L'\\' && path[2] != L'?') {
            return L"\\\\?\\UNC\\" + path.substr(2);
        }
        if (path.size() >= 2 && std::iswalpha(path[0]) && path[1] == L':') {
            const auto info = GetDriveInfo(path[0]);
            if (info.first == DRIVE_REMOTE) {
                if (path.size() >= 235 && !info.second.empty()) {
                    std::wstring fullUnc = info.second;
                    if (path.size() > 2) {
                        if (path[2] != L'\\' && fullUnc.back() != L'\\') fullUnc.push_back(L'\\');
                        fullUnc += path.substr((path[2] == L'\\') ? 3 : 2);
                    }
                    return L"\\\\?\\UNC\\" + fullUnc.substr(2);
                }
                return path;
            }
            return L"\\\\?\\" + path;
        }
        return path;
    }

    bool EnsureDirExists(const std::wstring& dir, DWORD& outErr) {
        outErr = 0;
        const std::wstring key = ToLowerKey(dir);
        {
            std::lock_guard<std::mutex> lk(mtx);
            if (verifiedDirs.find(key) != verifiedDirs.end()) {
                return true;
            }
        }
        if (!CreateDirectoryTreeWin32(dir, outErr)) {
            return false;
        }
        {
            std::lock_guard<std::mutex> lk(mtx);
            verifiedDirs.insert(key);
        }
        return true;
    }
};

bool ClearReadOnlyIfExistsLong(const std::wstring& longPath) {
    const DWORD attrs = GetFileAttributesW(longPath.c_str());
    if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_READONLY) != 0) {
        return SetFileAttributesW(longPath.c_str(), attrs & ~FILE_ATTRIBUTE_READONLY) != FALSE;
    }
    return true;
}

bool CopyFileSingleHandle(
    const std::wstring& srcLong,
    const std::wstring& tmpLong,
    const SyncTask& task,
    std::vector<BYTE>& ioBuf,
    uint64_t& outBytesReported,
    DWORD& outErr,
    bool& outSizeMismatch,
    uint64_t& outActualSize)
{
    outBytesReported = 0;
    outErr = 0;
    outSizeMismatch = false;
    outActualSize = 0;

    ScopedHandle hSrc(CreateFileW(
        srcLong.c_str(),
        GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN,
        nullptr));
    if (!hSrc.valid()) {
        outErr = GetLastError();
        return false;
    }

    ScopedHandle hDst(CreateFileW(
        tmpLong.c_str(),
        GENERIC_WRITE | FILE_WRITE_ATTRIBUTES,
        FILE_SHARE_READ,
        nullptr,
        CREATE_ALWAYS,
        FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN,
        nullptr));
    if (!hDst.valid()) {
        outErr = GetLastError();
        return false;
    }

    const DWORD chunkSize = static_cast<DWORD>(
        (task.size > LARGE_FILE_THRESHOLD) ? COPY_BUF_LARGE_BYTES : COPY_BUF_SMALL_BYTES);
    if (ioBuf.size() < chunkSize) {
        ioBuf.resize(chunkSize);
    }

    for (;;) {
        WaitIfSyncPaused();
        if (g_app.cancelSync.load(std::memory_order_relaxed)) {
            outErr = ERROR_REQUEST_ABORTED;
            return false;
        }

        DWORD bytesRead = 0;
        if (!ReadFile(hSrc.handle, ioBuf.data(), chunkSize, &bytesRead, nullptr)) {
            outErr = GetLastError();
            return false;
        }
        if (bytesRead == 0) {
            break;
        }

        DWORD totalWritten = 0;
        while (totalWritten < bytesRead) {
            if (g_app.cancelSync.load(std::memory_order_relaxed)) {
                outErr = ERROR_REQUEST_ABORTED;
                return false;
            }
            DWORD bytesWritten = 0;
            if (!WriteFile(hDst.handle, ioBuf.data() + totalWritten, bytesRead - totalWritten, &bytesWritten, nullptr)) {
                outErr = GetLastError();
                return false;
            }
            totalWritten += bytesWritten;
        }

        outBytesReported += bytesRead;
        g_app.syncBytesDone.fetch_add(bytesRead, std::memory_order_relaxed);
    }

    // Verify staged file byte size on the same open handle (zero extra SMB roundtrips)
    LARGE_INTEGER actualLi{};
    if (!GetFileSizeEx(hDst.handle, &actualLi)) {
        outErr = GetLastError();
        return false;
    }
    outActualSize = static_cast<uint64_t>(actualLi.QuadPart);
    if (outActualSize != task.size) {
        outSizeMismatch = true;
        outErr = ERROR_HANDLE_EOF;
        return false;
    }

    // Preserve source timestamps directly on the same open handle
    if (!SetFileTime(hDst.handle, &task.ftCreate, &task.ftAccess, &task.ftWrite)) {
        SetFileTime(hDst.handle, nullptr, nullptr, &task.ftWrite);
    }

    return true;
}

bool CopyFileVpnOptimized(
    const SyncTask& task,
    const LangStrings& tr,
    SyncSessionCache& cache,
    std::vector<BYTE>& ioBuf,
    std::wstring& outErr)
{
    static std::atomic<uint64_t> s_tempSeq{0};

    const size_t lastSlash = task.dstPath.rfind(L'\\');
    if (lastSlash == std::wstring::npos) {
        wchar_t buf[512]{};
        _snwprintf_s(buf, _countof(buf), _TRUNCATE, tr.errCopyCodeFmt, ERROR_INVALID_NAME, task.dstPath.c_str());
        outErr = buf;
        return false;
    }

    const std::wstring dstDir = task.dstPath.substr(0, lastSlash);
    DWORD mkdirErr = 0;
    if (!cache.EnsureDirExists(dstDir, mkdirErr)) {
        wchar_t buf[512]{};
        _snwprintf_s(buf, _countof(buf), _TRUNCATE, tr.errMkdirCodeFmt, mkdirErr, dstDir.c_str());
        outErr = buf;
        return false;
    }

    const uint64_t seq = s_tempSeq.fetch_add(1, std::memory_order_relaxed) + 1;
    wchar_t tmpName[64]{};
    swprintf_s(tmpName, L"~td_%lu_%llu.tmp", GetCurrentProcessId(), static_cast<unsigned long long>(seq));
    const std::wstring tmpPath = JoinPath(dstDir, tmpName);

    const std::wstring srcLong = cache.ResolveLongPath(task.srcPath);
    const std::wstring tmpLong = cache.ResolveLongPath(tmpPath);
    const std::wstring dstLong = cache.ResolveLongPath(task.dstPath);
    const bool dstIsRemote = cache.IsRemotePath(task.dstPath);

    DWORD lastErr = 0;
    bool copied = false;
    bool sizeMismatch = false;
    uint64_t actualSize = 0;

    for (int attempt = 0; attempt < VPN_TRANSIENT_RETRIES; ++attempt) {
        uint64_t bytesReported = 0;
        copied = CopyFileSingleHandle(srcLong, tmpLong, task, ioBuf, bytesReported, lastErr, sizeMismatch, actualSize);
        if (copied) break;

        DeleteFileW(tmpLong.c_str());
        RollbackSyncBytes(bytesReported);

        if (sizeMismatch || lastErr == ERROR_REQUEST_ABORTED || g_app.cancelSync.load(std::memory_order_relaxed)) {
            break;
        }
        if (!IsTransientNetworkError(lastErr) || attempt + 1 >= VPN_TRANSIENT_RETRIES) {
            break;
        }
        Sleep(static_cast<DWORD>(400 * (attempt + 1)));
    }

    if (!copied) {
        if (sizeMismatch) {
            wchar_t buf[512]{};
            _snwprintf_s(buf, _countof(buf), _TRUNCATE, tr.errSizeMismatchFmt,
                         static_cast<unsigned long long>(actualSize),
                         static_cast<unsigned long long>(task.size),
                         task.dstPath.c_str());
            outErr = buf;
        } else if (lastErr == ERROR_REQUEST_ABORTED || g_app.cancelSync.load(std::memory_order_relaxed)) {
            outErr = tr.errCopyAborted + task.dstPath;
        } else {
            wchar_t buf[512]{};
            _snwprintf_s(buf, _countof(buf), _TRUNCATE, tr.errCopyCodeFmt, lastErr, task.dstPath.c_str());
            outErr = buf;
        }
        return false;
    }

    // Only issue extra SMB attribute check when destination actually exists as read-only
    if (task.dstExists && task.dstReadOnly) {
        ClearReadOnlyIfExistsLong(dstLong);
    }

    // Skip synchronous WRITE_THROUGH flush stall on remote SMB shares (rename stays atomic in same folder)
    const DWORD moveFlags = dstIsRemote
        ? MOVEFILE_REPLACE_EXISTING
        : (MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);

    DWORD moveErr = 0;
    BOOL moved = FALSE;
    for (int attempt = 0; attempt < 4; ++attempt) {
        if (MoveFileExW(tmpLong.c_str(), dstLong.c_str(), moveFlags)) {
            moved = TRUE;
            break;
        }
        moveErr = GetLastError();
        if (!IsLockError(moveErr) && !IsTransientNetworkError(moveErr)) {
            break;
        }
        Sleep(static_cast<DWORD>(IsTransientNetworkError(moveErr) ? 350 * (attempt + 1) : 80 * (attempt + 1)));
    }

    if (!moved) {
        DeleteFileW(tmpLong.c_str());
        wchar_t buf[512]{};
        _snwprintf_s(buf, _countof(buf), _TRUNCATE, tr.errCopyCodeFmt, moveErr, task.dstPath.c_str());
        outErr = buf;
        return false;
    }

    return true;
}

bool DeleteFileWin32(const SyncTask& task, const LangStrings& tr, SyncSessionCache& cache, std::wstring& outErr) {
    const std::wstring dstLong = cache.ResolveLongPath(task.dstPath);
    if (task.dstReadOnly) {
        ClearReadOnlyIfExistsLong(dstLong);
    }
    DWORD err = 0;
    for (int attempt = 0; attempt < VPN_TRANSIENT_RETRIES; ++attempt) {
        if (DeleteFileW(dstLong.c_str())) {
            return true;
        }
        err = GetLastError();
        if (!IsTransientNetworkError(err) || attempt + 1 >= VPN_TRANSIENT_RETRIES) {
            break;
        }
        Sleep(static_cast<DWORD>(300 * (attempt + 1)));
    }
    wchar_t buf[512]{};
    _snwprintf_s(buf, _countof(buf), _TRUNCATE, tr.errDeleteCodeFmt, err, task.dstPath.c_str());
    outErr = buf;
    return false;
}

void StartSynchronize() {
    if (g_app.isScanning.load() || g_app.isSyncing.load()) return;
    HideAutoCompletePopup();

    const LangStrings& tr = Tr();
    std::vector<SyncTask> tasks;
    size_t countL2R = 0, countR2L = 0, countDel = 0;
    size_t smallTasks = 0;
    uint64_t totalCopyBytes = 0;

    for (size_t idx : g_app.filteredIndices) {
        const CompareItem& item = g_app.allItems[idx];
        if (item.action == SyncAction::CopyL2R && item.hasLeft) {
            SyncTask t;
            t.action = SyncAction::CopyL2R;
            t.srcPath = JoinPath(g_app.currentLeftDir, item.leftName);
            t.dstPath = JoinPath(g_app.currentRightDir, item.leftName);
            t.size = item.leftSize;
            t.dstExists = item.hasRight;
            t.dstReadOnly = item.rightReadOnly;
            t.ftCreate = item.leftCreate;
            t.ftAccess = item.leftAccess;
            t.ftWrite = item.leftWrite;
            if (t.size <= LARGE_FILE_THRESHOLD) ++smallTasks;
            totalCopyBytes += t.size;
            tasks.push_back(std::move(t));
            ++countL2R;
        } else if (item.action == SyncAction::CopyR2L && item.hasRight) {
            SyncTask t;
            t.action = SyncAction::CopyR2L;
            t.srcPath = JoinPath(g_app.currentRightDir, item.rightName);
            t.dstPath = JoinPath(g_app.currentLeftDir, item.rightName);
            t.size = item.rightSize;
            t.dstExists = item.hasLeft;
            t.dstReadOnly = item.leftReadOnly;
            t.ftCreate = item.rightCreate;
            t.ftAccess = item.rightAccess;
            t.ftWrite = item.rightWrite;
            if (t.size <= LARGE_FILE_THRESHOLD) ++smallTasks;
            totalCopyBytes += t.size;
            tasks.push_back(std::move(t));
            ++countR2L;
        } else if (item.action == SyncAction::DeleteRight && item.hasRight) {
            SyncTask t;
            t.action = SyncAction::DeleteRight;
            t.dstPath = JoinPath(g_app.currentRightDir, item.rightName);
            t.dstExists = true;
            t.dstReadOnly = item.rightReadOnly;
            ++smallTasks;
            tasks.push_back(std::move(t));
            ++countDel;
        }
    }

    if (tasks.empty()) {
        MessageBoxW(g_app.hMain, tr.msgNothingToSync, L"TwinDisk", MB_ICONINFORMATION | MB_OK);
        return;
    }

    wchar_t prompt[512]{};
    swprintf_s(prompt, tr.msgConfirmSyncFmt, tasks.size(), countL2R, countR2L, countDel);

    if (MessageBoxW(g_app.hMain, prompt, tr.msgConfirmSyncTitle, MB_OKCANCEL | MB_ICONQUESTION) != IDOK) {
        return;
    }

    if (g_app.workerThread.joinable()) {
        g_app.workerThread.join();
    }

    // Small-file-first ordering keeps high-latency VPN batches responsive
    std::stable_sort(tasks.begin(), tasks.end(), [](const SyncTask& a, const SyncTask& b) {
        const bool aDel = (a.action == SyncAction::DeleteRight);
        const bool bDel = (b.action == SyncAction::DeleteRight);
        if (aDel != bDel) return aDel;
        return a.size < b.size;
    });

    const bool useMoreWorkers = (smallTasks >= 16) || (smallTasks * 2 >= tasks.size());
    const size_t targetWorkers = useMoreWorkers ? COPY_WORKER_THREADS_MAX : COPY_WORKER_THREADS_LARGE;

    g_app.syncTotalBytes.store(totalCopyBytes, std::memory_order_relaxed);
    g_app.syncBytesDone.store(0, std::memory_order_relaxed);
    g_app.syncFilesDone.store(0, std::memory_order_relaxed);
    g_app.syncFilesTotal = tasks.size();
    g_app.syncStartTick = GetTickCount64();
    g_app.syncLastTick = g_app.syncStartTick;
    g_app.syncLastBytes = 0;
    g_app.syncSmoothedBps = 0.0;
    g_app.syncSmoothedEtaSec = -1.0;
    g_app.syncLastEtaTick = 0;
    g_app.syncCachedEtaStr = L"--";
    g_app.scanMarqueeActive = false;
    g_app.progressOverlayText = L"0%";

    g_app.isSyncing.store(true);
    g_app.isPaused.store(false);
    g_app.cancelSync.store(false);
    g_app.syncPauseStartTick = 0;
    SetUiBusy(true, true);

    SendMessageW(g_app.hProgress, PBM_SETRANGE32, 0, 1000);
    SendMessageW(g_app.hProgress, PBM_SETPOS, 0, 0);
    InvalidateRect(g_app.hProgress, nullptr, FALSE);
    SetWindowTextW(g_app.hStatusLabel, tr.statusSyncingInit);
    SetTimer(g_app.hMain, TIMER_SYNC_UI, 200, nullptr);

    {
        std::lock_guard<std::mutex> lk(g_app.syncSummaryMutex);
        g_app.lastSyncSummary = SyncSummary{};
    }

    HWND hMain = g_app.hMain;
    const Lang activeLang = g_app.lang;
    g_app.workerThread = std::thread([hMain, activeLang, targetWorkers, tasks = std::move(tasks)]() mutable {
        const LangStrings& langStr = kLangTable[static_cast<size_t>(activeLang)];
        const size_t total = tasks.size();
        SyncSessionCache sessionCache;
        std::atomic<size_t> nextIdx{0};
        std::atomic<size_t> okCount{0};
        std::atomic<size_t> errCount{0};
        std::mutex errMutex;
        std::vector<std::wstring> errors;

        const size_t numThreads = std::min(targetWorkers, total);
        std::vector<std::thread> pool;
        pool.reserve(numThreads);

        for (size_t t = 0; t < numThreads; ++t) {
            pool.emplace_back([&]() {
                std::vector<BYTE> ioBuf(COPY_BUF_LARGE_BYTES);
                while (!g_app.cancelSync.load(std::memory_order_relaxed)) {
                    WaitIfSyncPaused();
                    if (g_app.cancelSync.load(std::memory_order_relaxed)) break;

                    const size_t idx = nextIdx.fetch_add(1, std::memory_order_relaxed);
                    if (idx >= total) break;

                    const SyncTask& task = tasks[idx];
                    std::wstring errMsg;
                    bool ok = false;
                    if (task.action == SyncAction::DeleteRight) {
                        ok = DeleteFileWin32(task, langStr, sessionCache, errMsg);
                    } else {
                        ok = CopyFileVpnOptimized(task, langStr, sessionCache, ioBuf, errMsg);
                    }

                    if (ok) {
                        okCount.fetch_add(1, std::memory_order_relaxed);
                    } else {
                        errCount.fetch_add(1, std::memory_order_relaxed);
                        std::lock_guard<std::mutex> lk(errMutex);
                        if (errors.size() < 20) {
                            errors.push_back(std::move(errMsg));
                        }
                    }

                    g_app.syncFilesDone.fetch_add(1, std::memory_order_relaxed);
                }
            });
        }

        for (auto& th : pool) {
            th.join();
        }

        {
            std::lock_guard<std::mutex> lk(g_app.syncSummaryMutex);
            g_app.lastSyncSummary.successCount = okCount.load();
            g_app.lastSyncSummary.errorCount = errCount.load();
            g_app.lastSyncSummary.cancelled = g_app.cancelSync.load();
            g_app.lastSyncSummary.errors = std::move(errors);
        }

        PostMessageW(hMain, WM_APP_SYNC_DONE,
                     static_cast<WPARAM>(okCount.load()),
                     static_cast<LPARAM>(errCount.load()));
    });
}

// -----------------------------------------------------------------------------
// Custom Draw Helpers (Fluent Owner-Draw Buttons, ListView Rows, ComboBox)
// -----------------------------------------------------------------------------
void DrawToolbarVectorIconGdip(Gdiplus::Graphics& g, float cx, float cy, int ctrlId, COLORREF col, COLORREF bgCol, bool isPausedState) {
    const float s = static_cast<float>(g_app.dpi) / 96.0f;
    Gdiplus::Pen pen(ToGdipColor(col), 1.8f * s);
    pen.SetStartCap(Gdiplus::LineCapRound);
    pen.SetEndCap(Gdiplus::LineCapRound);
    pen.SetLineJoin(Gdiplus::LineJoinRound);

    Gdiplus::Pen thinPen(ToGdipColor(col), 1.5f * s);
    thinPen.SetStartCap(Gdiplus::LineCapRound);
    thinPen.SetEndCap(Gdiplus::LineCapRound);
    thinPen.SetLineJoin(Gdiplus::LineJoinRound);

    Gdiplus::SolidBrush fillBr(ToGdipColor(col));
    Gdiplus::SolidBrush bgBr(ToGdipColor(bgCol));

    switch (ctrlId) {
    case IDC_BTN_SHOW_L2R: {
        g.DrawLine(&pen, cx - 6.5f * s, cy, cx + 6.0f * s, cy);
        Gdiplus::PointF head[3] = {
            { cx + 1.5f * s, cy - 4.5f * s },
            { cx + 6.5f * s, cy },
            { cx + 1.5f * s, cy + 4.5f * s }
        };
        g.DrawLines(&pen, head, 3);
        break;
    }
    case IDC_BTN_SHOW_R2L: {
        g.DrawLine(&pen, cx + 6.5f * s, cy, cx - 6.0f * s, cy);
        Gdiplus::PointF head[3] = {
            { cx - 1.5f * s, cy - 4.5f * s },
            { cx - 6.5f * s, cy },
            { cx - 1.5f * s, cy + 4.5f * s }
        };
        g.DrawLines(&pen, head, 3);
        break;
    }
    case IDC_BTN_SHOW_EQ: {
        g.DrawLine(&pen, cx - 5.5f * s, cy - 2.9f * s, cx + 5.5f * s, cy - 2.9f * s);
        g.DrawLine(&pen, cx - 5.5f * s, cy + 2.9f * s, cx + 5.5f * s, cy + 2.9f * s);
        break;
    }
    case IDC_BTN_SHOW_DIFF: {
        g.DrawLine(&pen, cx - 5.5f * s, cy - 2.9f * s, cx + 5.5f * s, cy - 2.9f * s);
        g.DrawLine(&pen, cx - 5.5f * s, cy + 2.9f * s, cx + 5.5f * s, cy + 2.9f * s);
        g.DrawLine(&pen, cx - 3.0f * s, cy + 5.8f * s, cx + 3.0f * s, cy - 5.8f * s);
        break;
    }
    case IDC_BTN_SHOW_DUPS: {
        Gdiplus::GraphicsPath backPath;
        AddRoundRectPath(backPath, cx - 2.3f * s, cy - 6.5f * s, 8.8f * s, 8.8f * s, 1.8f * s);
        g.DrawPath(&thinPen, &backPath);

        Gdiplus::GraphicsPath frontPath;
        AddRoundRectPath(frontPath, cx - 6.5f * s, cy - 2.3f * s, 8.8f * s, 8.8f * s, 1.8f * s);
        g.FillPath(&bgBr, &frontPath);
        g.DrawPath(&thinPen, &frontPath);
        break;
    }
    case IDC_BTN_SHOW_SINGLES: {
        Gdiplus::GraphicsPath sqPath;
        AddRoundRectPath(sqPath, cx - 5.8f * s, cy - 5.8f * s, 11.6f * s, 11.6f * s, 2.2f * s);
        g.DrawPath(&thinPen, &sqPath);
        g.FillEllipse(&fillBr, cx - 2.2f * s, cy - 2.2f * s, 4.4f * s, 4.4f * s);
        break;
    }
    case IDC_CHK_SUBDIRS: {
        Gdiplus::PointF topFolder[7] = {
            { cx - 6.5f * s, cy - 6.0f * s },
            { cx - 2.0f * s, cy - 6.0f * s },
            { cx - 0.5f * s, cy - 4.3f * s },
            { cx + 3.5f * s, cy - 4.3f * s },
            { cx + 3.5f * s, cy - 0.2f * s },
            { cx - 6.5f * s, cy - 0.2f * s },
            { cx - 6.5f * s, cy - 6.0f * s }
        };
        g.DrawLines(&thinPen, topFolder, 7);

        Gdiplus::PointF branch[3] = {
            { cx - 3.6f * s, cy - 0.2f * s },
            { cx - 3.6f * s, cy + 4.4f * s },
            { cx - 0.6f * s, cy + 4.4f * s }
        };
        g.DrawLines(&thinPen, branch, 3);

        Gdiplus::GraphicsPath childPath;
        AddRoundRectPath(childPath, cx - 0.4f * s, cy + 1.1f * s, 7.2f * s, 5.8f * s, 1.3f * s);
        g.DrawPath(&thinPen, &childPath);
        break;
    }
    case IDC_CHK_ASYMMETRIC: {
        g.DrawLine(&pen, cx - 6.5f * s, cy, cx + 2.0f * s, cy);
        Gdiplus::PointF head[3] = {
            { cx - 1.5f * s, cy - 3.8f * s },
            { cx + 2.3f * s, cy },
            { cx - 1.5f * s, cy + 3.8f * s }
        };
        g.DrawLines(&pen, head, 3);
        g.DrawLine(&pen, cx + 5.8f * s, cy - 6.0f * s, cx + 5.8f * s, cy + 6.0f * s);
        break;
    }
    case IDC_BTN_COMPARE: {
        Gdiplus::Pen cPen(ToGdipColor(col), 1.65f * s);
        cPen.SetStartCap(Gdiplus::LineCapRound);
        cPen.SetEndCap(Gdiplus::LineCapRound);
        cPen.SetLineJoin(Gdiplus::LineJoinRound);

        g.DrawLine(&cPen, cx - 5.2f * s, cy - 2.9f * s, cx + 5.0f * s, cy - 2.9f * s);
        Gdiplus::PointF topHead[3] = {
            { cx + 2.0f * s, cy - 5.6f * s },
            { cx + 5.2f * s, cy - 2.9f * s },
            { cx + 2.0f * s, cy - 0.2f * s }
        };
        g.DrawLines(&cPen, topHead, 3);

        g.DrawLine(&cPen, cx + 5.2f * s, cy + 2.9f * s, cx - 5.0f * s, cy + 2.9f * s);
        Gdiplus::PointF botHead[3] = {
            { cx - 2.0f * s, cy + 0.2f * s },
            { cx - 5.2f * s, cy + 2.9f * s },
            { cx - 2.0f * s, cy + 5.6f * s }
        };
        g.DrawLines(&cPen, botHead, 3);
        break;
    }
    case IDC_BTN_SYNC: {
        Gdiplus::PointF tri[3] = {
            { cx - 3.8f * s, cy - 5.4f * s },
            { cx + 5.2f * s, cy },
            { cx - 3.8f * s, cy + 5.4f * s }
        };
        g.FillPolygon(&fillBr, tri, 3);
        break;
    }
    case IDC_BTN_PAUSE: {
        if (isPausedState) {
            Gdiplus::PointF tri[3] = {
                { cx - 3.6f * s, cy - 5.6f * s },
                { cx + 5.6f * s, cy },
                { cx - 3.6f * s, cy + 5.6f * s }
            };
            g.FillPolygon(&fillBr, tri, 3);
        } else {
            Gdiplus::GraphicsPath b1, b2;
            AddRoundRectPath(b1, cx - 4.7f * s, cy - 5.4f * s, 3.2f * s, 10.8f * s, 1.0f * s);
            AddRoundRectPath(b2, cx + 1.5f * s, cy - 5.4f * s, 3.2f * s, 10.8f * s, 1.0f * s);
            g.FillPath(&fillBr, &b1);
            g.FillPath(&fillBr, &b2);
        }
        break;
    }
    case IDC_BTN_CANCEL: {
        g.DrawLine(&pen, cx - 4.8f * s, cy - 4.8f * s, cx + 4.8f * s, cy + 4.8f * s);
        g.DrawLine(&pen, cx + 4.8f * s, cy - 4.8f * s, cx - 4.8f * s, cy + 4.8f * s);
        break;
    }
    case IDC_PK_BTN_GO: {
        Gdiplus::PointF shaft[3] = {
            { cx + 4.8f * s, cy - 4.5f * s },
            { cx + 4.8f * s, cy + 2.0f * s },
            { cx - 4.8f * s, cy + 2.0f * s }
        };
        g.DrawLines(&pen, shaft, 3);
        Gdiplus::PointF head[3] = {
            { cx - 1.6f * s, cy - 1.2f * s },
            { cx - 5.0f * s, cy + 2.0f * s },
            { cx - 1.6f * s, cy + 5.2f * s }
        };
        g.DrawLines(&pen, head, 3);
        break;
    }
    case IDC_PK_BTN_UP: {
        g.DrawLine(&pen, cx, cy + 5.2f * s, cx, cy - 4.8f * s);
        Gdiplus::PointF head[3] = {
            { cx - 3.6f * s, cy - 1.4f * s },
            { cx, cy - 5.0f * s },
            { cx + 3.6f * s, cy - 1.4f * s }
        };
        g.DrawLines(&pen, head, 3);
        break;
    }
    default:
        break;
    }
}

void DrawOwnerButton(const DRAWITEMSTRUCT* dis) {
    if (!dis || dis->CtlType != ODT_BUTTON) return;
    HDC hdc = dis->hDC;
    RECT rc = dis->rcItem;
    const int w = rc.right - rc.left;
    const int h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0) return;

    const int id = static_cast<int>(dis->CtlID);
    const bool dark = g_app.darkMode;
    const bool disabled = (dis->itemState & ODS_DISABLED) != 0;
    const bool pressed = (dis->itemState & ODS_SELECTED) != 0;
    const bool focused = (dis->itemState & ODS_FOCUS) != 0 && (dis->itemState & ODS_NOFOCUSRECT) == 0;
    const bool hovered = !disabled && (GetPropW(dis->hwndItem, L"TD_HOV") != nullptr);

    const COLORREF parentBg = dark ? DARK_BG_COLOR : LIGHT_BG_COLOR;

    bool isToggle = false;
    bool isChecked = false;
    bool isToolbarSquareToggle = false;
    if (id == IDC_BTN_SHOW_L2R) { isToggle = true; isToolbarSquareToggle = true; isChecked = g_app.showL2R; }
    else if (id == IDC_BTN_SHOW_EQ) { isToggle = true; isToolbarSquareToggle = true; isChecked = g_app.showEq; }
    else if (id == IDC_BTN_SHOW_DIFF) { isToggle = true; isToolbarSquareToggle = true; isChecked = g_app.showDiff; }
    else if (id == IDC_BTN_SHOW_R2L) { isToggle = true; isToolbarSquareToggle = true; isChecked = g_app.showR2L; }
    else if (id == IDC_BTN_SHOW_DUPS) { isToggle = true; isToolbarSquareToggle = true; isChecked = g_app.showDups; }
    else if (id == IDC_BTN_SHOW_SINGLES) { isToggle = true; isToolbarSquareToggle = true; isChecked = g_app.showSingles; }
    else if (id == IDC_CHK_SUBDIRS) { isToggle = true; isToolbarSquareToggle = true; isChecked = g_app.optSubdirs; }
    else if (id == IDC_CHK_ASYMMETRIC) { isToggle = true; isToolbarSquareToggle = true; isChecked = g_app.optAsymmetric; }
    else if (id == IDC_BTN_EXT_ALL) { isToggle = true; isChecked = g_app.extAll; }
    else if (id >= IDC_EXT_BASE && id < IDC_EXT_BASE + static_cast<int>(g_app.extButtons.size())) {
        isToggle = true;
        isChecked = g_app.extButtons[static_cast<size_t>(id - IDC_EXT_BASE)].checked;
    }

    const bool isPausedNow = g_app.isPaused.load();
    const bool isExtChip = (id == IDC_BTN_EXT_ALL) ||
                           (id >= IDC_EXT_BASE && id < IDC_EXT_BASE + static_cast<int>(g_app.extButtons.size()));
    const bool isRounded7 = isToolbarSquareToggle || isExtChip ||
                            id == IDC_BTN_COMPARE || id == IDC_BTN_SYNC ||
                            id == IDC_BTN_PAUSE || id == IDC_BTN_CANCEL;

    COLORREF bgCol = dark ? DARK_BTN_COLOR : LIGHT_BTN_COLOR;
    COLORREF borderCol = dark ? DARK_BORDER_COLOR : LIGHT_BORDER_COLOR;
    COLORREF textCol = dark ? DARK_TEXT_COLOR : LIGHT_TEXT_COLOR;
    bool useBold = false;

    if (id == IDC_BTN_COMPARE || id == IDC_PK_BTN_OK) {
        if (!disabled) {
            bgCol = pressed ? ACCENT_BLUE_PRESS : (hovered ? ACCENT_BLUE_HOVER : ACCENT_BLUE);
            borderCol = ACCENT_BLUE_BORDER;
            textCol = RGB(244, 247, 250);
            useBold = true;
        } else {
            bgCol = dark ? DARK_SURFACE_COLOR : RGB(228, 232, 238);
            borderCol = dark ? DARK_BORDER_COLOR : LIGHT_BORDER_COLOR;
            textCol = dark ? DARK_MUTED_TEXT : LIGHT_MUTED_TEXT;
        }
    } else if (id == IDC_BTN_SYNC) {
        if (!disabled) {
            bgCol = pressed ? ACCENT_GREEN_PRESS : (hovered ? ACCENT_GREEN_HOVER : ACCENT_GREEN);
            borderCol = ACCENT_GREEN_BORDER;
            textCol = RGB(244, 248, 244);
            useBold = true;
        } else {
            bgCol = dark ? DARK_SURFACE_COLOR : RGB(228, 232, 238);
            borderCol = dark ? DARK_BORDER_COLOR : LIGHT_BORDER_COLOR;
            textCol = dark ? DARK_MUTED_TEXT : LIGHT_MUTED_TEXT;
        }
    } else if (id == IDC_BTN_PAUSE) {
        if (disabled) {
            bgCol = dark ? DARK_SURFACE_COLOR : RGB(236, 239, 244);
            borderCol = dark ? DARK_BORDER_COLOR : LIGHT_BORDER_COLOR;
            textCol = dark ? RGB(102, 110, 124) : RGB(166, 174, 186);
        } else if (isPausedNow) {
            bgCol = pressed ? ACCENT_AMBER_PRESS : (hovered ? ACCENT_AMBER_HOVER : ACCENT_AMBER);
            borderCol = ACCENT_AMBER_HOVER;
            textCol = RGB(255, 252, 246);
            useBold = true;
        } else {
            bgCol = pressed ? ACCENT_AMBER_PRESS : (hovered ? ACCENT_AMBER : (dark ? RGB(54, 48, 42) : RGB(248, 239, 226)));
            borderCol = ACCENT_AMBER;
            textCol = hovered ? RGB(255, 252, 246) : (dark ? RGB(232, 186, 134) : RGB(156, 100, 54));
        }
    } else if (id == IDC_BTN_CANCEL) {
        if (disabled) {
            bgCol = dark ? DARK_SURFACE_COLOR : RGB(236, 239, 244);
            borderCol = dark ? DARK_BORDER_COLOR : LIGHT_BORDER_COLOR;
            textCol = dark ? RGB(102, 110, 124) : RGB(166, 174, 186);
        } else {
            bgCol = pressed ? ACCENT_RED_PRESS : (hovered ? ACCENT_RED_HOVER : ACCENT_RED);
            borderCol = hovered ? ACCENT_RED_HOVER : RGB(202, 116, 124);
            textCol = RGB(252, 244, 245);
            useBold = true;
        }
    } else if (isToggle) {
        if (isChecked) {
            bgCol = pressed ? ACCENT_BLUE_PRESS : (hovered ? ACCENT_BLUE_HOVER : ACCENT_BLUE);
            borderCol = dark ? ACCENT_BLUE_BORDER : ACCENT_BLUE_PRESS;
            textCol = RGB(244, 247, 250);
            useBold = true;
        } else {
            bgCol = dark
                ? (hovered ? DARK_BTN_HOVER : DARK_SURFACE_COLOR)
                : (hovered ? LIGHT_BTN_HOVER : LIGHT_SURFACE_COLOR);
            borderCol = dark ? DARK_BORDER_COLOR : LIGHT_BORDER_COLOR;
            textCol = dark ? RGB(148, 156, 170) : RGB(106, 114, 128);
        }
        if (disabled) {
            if (isChecked) {
                bgCol = dark ? RGB(54, 72, 94) : RGB(168, 188, 212);
                borderCol = dark ? RGB(78, 102, 132) : RGB(168, 188, 212);
                textCol = dark ? RGB(196, 208, 222) : RGB(255, 255, 255);
            } else {
                bgCol = dark ? DARK_SURFACE_COLOR : RGB(236, 239, 244);
                textCol = dark ? RGB(92, 98, 112) : RGB(170, 176, 186);
            }
        }
    } else {
        if (disabled) {
            bgCol = dark ? DARK_SURFACE_COLOR : RGB(236, 239, 244);
            textCol = dark ? DARK_MUTED_TEXT : LIGHT_MUTED_TEXT;
        } else if (pressed) {
            bgCol = dark ? RGB(42, 46, 54) : RGB(224, 229, 236);
        } else if (hovered) {
            bgCol = dark ? DARK_BTN_HOVER : LIGHT_BTN_HOVER;
            borderCol = dark ? RGB(96, 106, 124) : RGB(164, 174, 190);
        }
    }

    const COLORREF drawBorder = focused ? (dark ? DARK_FOCUS_BORDER : LIGHT_FOCUS_BORDER) : borderCol;
    const float radius = isRounded7 ? ScaleDpiF(7.0f) : ScaleDpiF(5.0f);
    const std::wstring text = GetWindowTextStr(dis->hwndItem);

    HDC memDc = CreateCompatibleDC(hdc);
    HBITMAP memBmp = CreateCompatibleBitmap(hdc, w, h);
    HGDIOBJ oldBmp = SelectObject(memDc, memBmp);

    {
        Gdiplus::Graphics g(memDc);
        g.Clear(ToGdipColor(parentBg));
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);

        Gdiplus::GraphicsPath btnPath;
        AddRoundRectPath(btnPath, 0.5f, 0.5f, static_cast<float>(w) - 1.5f, static_cast<float>(h) - 1.5f, radius);
        Gdiplus::SolidBrush fillBr(ToGdipColor(bgCol));
        Gdiplus::Pen borderPen(ToGdipColor(drawBorder), 1.0f);
        g.FillPath(&fillBr, &btnPath);
        g.DrawPath(&borderPen, &btnPath);

        if (isToolbarSquareToggle || id == IDC_BTN_PAUSE || id == IDC_BTN_CANCEL || id == IDC_PK_BTN_GO || id == IDC_PK_BTN_UP) {
            DrawToolbarVectorIconGdip(g, static_cast<float>(w) * 0.5f, static_cast<float>(h) * 0.5f, id, textCol, bgCol, isPausedNow);
        } else if (id == IDC_BTN_COMPARE || id == IDC_BTN_SYNC) {
            HGDIOBJ oldF = SelectObject(memDc, (useBold && g_app.hFontBold) ? g_app.hFontBold : g_app.hFont);
            SIZE sz{};
            GetTextExtentPoint32W(memDc, text.c_str(), static_cast<int>(text.size()), &sz);
            SelectObject(memDc, oldF);

            const int iconW = ScaleDpi(14);
            const int iconGap = ScaleDpi(6);
            const int totalW = iconW + iconGap + static_cast<int>(sz.cx);
            const int startX = std::max(ScaleDpi(6), (w - totalW) / 2);
            DrawToolbarVectorIconGdip(g, static_cast<float>(startX + iconW / 2), static_cast<float>(h) * 0.5f, id, textCol, bgCol, false);
        }
    }

    if (!(isToolbarSquareToggle || id == IDC_BTN_PAUSE || id == IDC_BTN_CANCEL || id == IDC_PK_BTN_GO || id == IDC_PK_BTN_UP)) {
        HGDIOBJ oldFont = SelectObject(memDc, (useBold && g_app.hFontBold) ? g_app.hFontBold : g_app.hFont);
        SetBkMode(memDc, TRANSPARENT);
        SetTextColor(memDc, textCol);

        if (id == IDC_BTN_COMPARE || id == IDC_BTN_SYNC) {
            SIZE sz{};
            GetTextExtentPoint32W(memDc, text.c_str(), static_cast<int>(text.size()), &sz);
            const int iconW = ScaleDpi(14);
            const int iconGap = ScaleDpi(6);
            const int totalW = iconW + iconGap + static_cast<int>(sz.cx);
            const int startX = std::max(ScaleDpi(6), (w - totalW) / 2);
            RECT lblRc{ startX + iconW + iconGap, 0, w - ScaleDpi(6), h };
            DrawTextW(memDc, text.c_str(), -1, &lblRc, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
        } else {
            RECT txtRc{ ScaleDpi(4), ScaleDpi(1), w - ScaleDpi(4), h - ScaleDpi(1) };
            DrawTextW(memDc, text.c_str(), -1, &txtRc, DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
        }
        SelectObject(memDc, oldFont);
    }

    BitBlt(hdc, rc.left, rc.top, w, h, memDc, 0, 0, SRCCOPY);
    SelectObject(memDc, oldBmp);
    DeleteObject(memBmp);
    DeleteDC(memDc);
}

LRESULT HandleListViewCustomDraw(NMLVCUSTOMDRAW* cd) {
    switch (cd->nmcd.dwDrawStage) {
    case CDDS_PREPAINT:
        return CDRF_NOTIFYITEMDRAW;

    case CDDS_ITEMPREPAINT:
        return CDRF_NOTIFYSUBITEMDRAW;

    case CDDS_ITEMPREPAINT | CDDS_SUBITEM: {
        const size_t row = static_cast<size_t>(cd->nmcd.dwItemSpec);
        if (row >= g_app.filteredIndices.size()) {
            return CDRF_DODEFAULT;
        }
        const CompareItem& item = g_app.allItems[g_app.filteredIndices[row]];
        const bool isSelected = (ListView_GetItemState(cd->nmcd.hdr.hwndFrom, static_cast<int>(row), LVIS_SELECTED) & LVIS_SELECTED) != 0;
        const bool dark = g_app.darkMode;

        if (isSelected) {
            cd->clrTextBk = dark ? DARK_SEL_COLOR : LIGHT_SEL_COLOR;
            cd->clrText = dark ? DARK_TEXT_COLOR : LIGHT_TEXT_COLOR;
            return CDRF_NEWFONT;
        }

        cd->clrTextBk = dark
            ? (((row % 2) == 0) ? DARK_BG_COLOR : DARK_ROW_ALT_COLOR)
            : (((row % 2) == 0) ? LIGHT_SURFACE_COLOR : LIGHT_ROW_ALT_COLOR);

        COLORREF textCol = dark ? DARK_TEXT_COLOR : LIGHT_TEXT_COLOR;
        switch (item.action) {
        case SyncAction::CopyL2R:     textCol = dark ? RGB(163, 190, 140) : RGB(42, 120, 68);  break; // Nord Aurora green
        case SyncAction::CopyR2L:     textCol = dark ? RGB(136, 192, 208) : RGB(54, 98, 142);  break; // Nord Frost blue
        case SyncAction::Conflict:    textCol = dark ? RGB(208, 135, 112) : RGB(180, 68, 52);  break; // Nord Aurora orange
        case SyncAction::DeleteRight: textCol = dark ? RGB(191, 97, 106)  : RGB(156, 44, 52);  break; // Nord Aurora red
        case SyncAction::Equal:       textCol = dark ? RGB(148, 156, 170) : RGB(96, 104, 118); break;
        case SyncAction::Ignore:      textCol = dark ? RGB(122, 125, 134) : RGB(142, 146, 156); break;
        }

        if (cd->iSubItem == 3) {
            cd->clrText = textCol;
            if (g_app.hFontBold) {
                SelectObject(cd->nmcd.hdc, g_app.hFontBold);
                return CDRF_NEWFONT;
            }
            return CDRF_DODEFAULT;
        }

        if (cd->iSubItem == 0 || cd->iSubItem == 6) {
            cd->clrText = textCol;
        } else {
            cd->clrText = (item.action == SyncAction::Ignore)
                ? (dark ? RGB(122, 125, 134) : RGB(142, 146, 156))
                : (dark ? DARK_TEXT_COLOR : LIGHT_TEXT_COLOR);
        }
        return CDRF_DODEFAULT;
    }
    }
    return CDRF_DODEFAULT;
}

// -----------------------------------------------------------------------------
// Drag & Drop + Subclasses for Path Edits and Virtual ListView
// -----------------------------------------------------------------------------
void HandleDropFiles(HDROP hDrop, HWND targetEdit) {
    wchar_t pathBuf[MAX_PATH * 2]{};
    if (DragQueryFileW(hDrop, 0, pathBuf, static_cast<UINT>(_countof(pathBuf))) > 0) {
        std::wstring dropped = TrimPath(pathBuf);
        const DWORD attrs = GetFileAttributesW(dropped.c_str());
        if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0) {
            const size_t slash = dropped.rfind(L'\\');
            if (slash != std::wstring::npos) {
                dropped = dropped.substr(0, slash);
                if (dropped.size() == 2 && dropped[1] == L':') {
                    dropped.push_back(L'\\');
                }
            }
        }
        g_app.acSuppressChange = true;
        SetWindowTextW(targetEdit, dropped.c_str());
        g_app.acSuppressChange = false;
    }
    DragFinish(hDrop);
}

LRESULT CALLBACK PathEditSubclassProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR /*dwRefData*/) {
    (void)uIdSubclass;
    if (uMsg == WM_GETDLGCODE) {
        LRESULT code = DefSubclassProc(hwnd, uMsg, wParam, lParam);
        if (lParam != 0) {
            const auto* msg = reinterpret_cast<const MSG*>(lParam);
            if (msg->message == WM_KEYDOWN) {
                if (msg->wParam == VK_RETURN) {
                    return code | DLGC_WANTMESSAGE;
                }
                if (msg->wParam == VK_ESCAPE && g_app.hAcPopup && IsWindowVisible(g_app.hAcPopup)) {
                    return code | DLGC_WANTMESSAGE;
                }
                if (msg->wParam == VK_TAB) {
                    const bool popupVis = g_app.hAcPopup && IsWindowVisible(g_app.hAcPopup);
                    const bool shiftDown = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
                    if (popupVis || (!shiftDown && GetWindowTextLengthW(hwnd) > 0)) {
                        return code | DLGC_WANTTAB;
                    }
                }
            }
        }
        return code;
    }
    if (uMsg == WM_SETFOCUS || uMsg == WM_KILLFOCUS) {
        if (uMsg == WM_KILLFOCUS) {
            POINT pt{};
            GetCursorPos(&pt);
            if (!g_app.hAcPopup || WindowFromPoint(pt) != g_app.hAcPopup) {
                HideAutoCompletePopup();
            }
        }
        if (g_app.hMain) {
            const RECT& boxRc = (hwnd == g_app.hEditLeft) ? g_app.rcEditLeftBox : g_app.rcEditRightBox;
            InvalidateRect(g_app.hMain, &boxRc, FALSE);
        }
    }
    if (uMsg == WM_DROPFILES) {
        if (!g_app.isScanning.load() && !g_app.isSyncing.load()) {
            HandleDropFiles(reinterpret_cast<HDROP>(wParam), hwnd);
        } else {
            DragFinish(reinterpret_cast<HDROP>(wParam));
        }
        return 0;
    }
    if (HandleEditAutoCompleteKeys(hwnd, uMsg, wParam)) {
        return 0;
    }
    if (uMsg == WM_CHAR && wParam == VK_TAB) {
        return 0;
    }
    if (uMsg == WM_TIMER && wParam == TIMER_AUTOCOMPLETE) {
        KillTimer(hwnd, TIMER_AUTOCOMPLETE);
        TriggerAsyncAutoComplete(hwnd, false);
        return 0;
    }
    if (uMsg == WM_KEYDOWN) {
        if (wParam == VK_RETURN) {
            if (g_app.hAcPopup && IsWindowVisible(g_app.hAcPopup)) {
                const int sel = static_cast<int>(SendMessageW(g_app.hAcPopup, LB_GETCURSEL, 0, 0));
                if (sel != LB_ERR) {
                    AcceptAutoCompleteItem(sel);
                    return 0;
                }
                HideAutoCompletePopup();
            }
            StartCompare();
            return 0;
        }
        if (wParam == VK_F5) {
            StartCompare();
            return 0;
        }
    }
    const LRESULT res = DefSubclassProc(hwnd, uMsg, wParam, lParam);
    if ((uMsg == WM_CHAR || uMsg == WM_PASTE || uMsg == WM_CUT || uMsg == WM_CLEAR) && !g_app.acSuppressChange) {
        if (wParam != VK_RETURN && wParam != VK_ESCAPE && wParam != VK_TAB) {
            SetTimer(hwnd, TIMER_AUTOCOMPLETE, 150, nullptr);
        }
    }
    return res;
}

LRESULT CALLBACK ListViewSubclassProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR /*dwRefData*/) {
    (void)uIdSubclass;
    if (uMsg == WM_NCPAINT) {
        const LRESULT r = DefSubclassProc(hwnd, uMsg, wParam, lParam);
        PaintControlBorder(hwnd);
        return r;
    }
    if (uMsg == WM_NOTIFY) {
        const auto* nm = reinterpret_cast<const NMHDR*>(lParam);
        if (nm->hwndFrom == ListView_GetHeader(hwnd) && nm->code == NM_CUSTOMDRAW) {
            return HandleHeaderCustomDraw(nm->hwndFrom, reinterpret_cast<NMLVCUSTOMDRAW*>(lParam), g_app.sortCol, g_app.sortAsc);
        }
    }
    if (uMsg == WM_KEYDOWN) {
        if (wParam == VK_SPACE) {
            if (!g_app.isScanning.load() && !g_app.isSyncing.load()) {
                int sel = -1;
                while ((sel = ListView_GetNextItem(hwnd, sel, LVNI_SELECTED)) != -1) {
                    CycleRowAction(sel);
                }
                UpdateStatusLabel();
            }
            return 0;
        }
        if (wParam == VK_F5) {
            StartCompare();
            return 0;
        }
    }
    return DefSubclassProc(hwnd, uMsg, wParam, lParam);
}

// -----------------------------------------------------------------------------
// Main Window Creation & Window Procedure
// -----------------------------------------------------------------------------
void CreateMainControls(HWND hwnd) {
    const LangStrings& tr = Tr();

    g_app.hEditLeft = CreateWindowExW(0, L"EDIT", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
        0, 0, 100, 16, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_EDIT_LEFT)), g_app.hInst, nullptr);
    g_app.hBtnBrowseLeft = CreateWindowExW(0, L"BUTTON", L"...",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        0, 0, 32, 24, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_BROWSE_LEFT)), g_app.hInst, nullptr);
    g_app.hBtnSwap = CreateWindowExW(0, L"BUTTON", L"\u21C4",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        0, 0, 36, 24, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_SWAP)), g_app.hInst, nullptr);
    g_app.hEditRight = CreateWindowExW(0, L"EDIT", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
        0, 0, 100, 16, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_EDIT_RIGHT)), g_app.hInst, nullptr);
    g_app.hBtnBrowseRight = CreateWindowExW(0, L"BUTTON", L"...",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        0, 0, 32, 24, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_BROWSE_RIGHT)), g_app.hInst, nullptr);

    g_app.hBtnCompare = CreateWindowExW(0, L"BUTTON", tr.btnCompare,
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        0, 0, 130, 38, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_COMPARE)), g_app.hInst, nullptr);

    g_app.hBtnShowL2R = CreateWindowExW(0, L"BUTTON", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        0, 0, 38, 38, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_SHOW_L2R)), g_app.hInst, nullptr);
    g_app.hBtnShowR2L = CreateWindowExW(0, L"BUTTON", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        0, 0, 38, 38, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_SHOW_R2L)), g_app.hInst, nullptr);
    g_app.hBtnShowDiff = CreateWindowExW(0, L"BUTTON", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        0, 0, 38, 38, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_SHOW_DIFF)), g_app.hInst, nullptr);
    g_app.hBtnShowEq = CreateWindowExW(0, L"BUTTON", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        0, 0, 38, 38, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_SHOW_EQ)), g_app.hInst, nullptr);
    g_app.hBtnShowDups = CreateWindowExW(0, L"BUTTON", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        0, 0, 38, 38, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_SHOW_DUPS)), g_app.hInst, nullptr);
    g_app.hBtnShowSingles = CreateWindowExW(0, L"BUTTON", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        0, 0, 38, 38, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_SHOW_SINGLES)), g_app.hInst, nullptr);

    g_app.hChkSubdirs = CreateWindowExW(0, L"BUTTON", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        0, 0, 38, 38, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_CHK_SUBDIRS)), g_app.hInst, nullptr);
    g_app.hChkAsymmetric = CreateWindowExW(0, L"BUTTON", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        0, 0, 38, 38, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_CHK_ASYMMETRIC)), g_app.hInst, nullptr);

    g_app.hBtnSync = CreateWindowExW(0, L"BUTTON", tr.btnSync,
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        0, 0, 118, 38, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_SYNC)), g_app.hInst, nullptr);
    g_app.hBtnPause = CreateWindowExW(0, L"BUTTON", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_DISABLED | BS_OWNERDRAW,
        0, 0, 38, 38, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_PAUSE)), g_app.hInst, nullptr);
    g_app.hBtnCancel = CreateWindowExW(0, L"BUTTON", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_DISABLED | BS_OWNERDRAW,
        0, 0, 38, 38, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_CANCEL)), g_app.hInst, nullptr);

    g_app.hLblExt = CreateWindowExW(0, L"STATIC", tr.lblExtensions,
        WS_CHILD | WS_VISIBLE | SS_CENTERIMAGE,
        0, 0, 78, 22, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_LBL_EXT)), g_app.hInst, nullptr);
    g_app.hBtnExtAll = CreateWindowExW(0, L"BUTTON", tr.btnExtAll,
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        0, 0, 56, 22, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_EXT_ALL)), g_app.hInst, nullptr);

    g_app.hListView = CreateWindowExW(0, WC_LISTVIEWW, L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_BORDER | LVS_REPORT | LVS_OWNERDATA | LVS_SHOWSELALWAYS,
        0, 0, 400, 300, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_LISTVIEW)), g_app.hInst, nullptr);
    ListView_SetExtendedListViewStyle(g_app.hListView,
        LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);

    struct ColDef { const wchar_t* title; int fmt; int width; };
    const ColDef cols[] = {
        { tr.colNameLeft,  LVCFMT_LEFT,   220 },
        { tr.colSizeLeft,  LVCFMT_RIGHT,  95  },
        { tr.colDateLeft,  LVCFMT_CENTER, 130 },
        { tr.colAction,    LVCFMT_CENTER, 68  },
        { tr.colDateRight, LVCFMT_CENTER, 130 },
        { tr.colSizeRight, LVCFMT_RIGHT,  95  },
        { tr.colNameRight, LVCFMT_LEFT,   220 }
    };
    for (int i = 0; i < 7; ++i) {
        LVCOLUMNW lvc{};
        lvc.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT;
        lvc.fmt = cols[i].fmt;
        lvc.cx = ScaleDpi(cols[i].width);
        lvc.pszText = const_cast<LPWSTR>(cols[i].title);
        ListView_InsertColumn(g_app.hListView, i, &lvc);
    }

    g_app.hProgress = CreateWindowExW(0, PROGRESS_CLASSW, nullptr,
        WS_CHILD | WS_VISIBLE | PBS_SMOOTH,
        0, 0, 220, 22, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_PROGRESS)), g_app.hInst, nullptr);
    g_app.hStatusLabel = CreateWindowExW(0, L"STATIC", L"",
        WS_CHILD | WS_VISIBLE | SS_LEFT | SS_CENTERIMAGE | SS_ENDELLIPSIS,
        0, 0, 400, 22, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_STATUS_LABEL)), g_app.hInst, nullptr);

    g_app.hAcPopup = CreateWindowExW(
        WS_EX_TOOLWINDOW,
        L"LISTBOX",
        L"",
        WS_POPUP | WS_BORDER | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT,
        0, 0, 300, 140,
        hwnd,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_AC_POPUP)),
        g_app.hInst, nullptr);

    g_app.hToolTip = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
        TOOLTIP_WND_CLASS,
        nullptr,
        WS_POPUP,
        0, 0, 10, 10,
        hwnd, nullptr, g_app.hInst, nullptr);
    g_app.tipTexts.clear();
    AddToolTip(g_app.hToolTip, g_app.hBtnBrowseLeft, tr.tipBrowseLeft);
    AddToolTip(g_app.hToolTip, g_app.hBtnSwap, tr.tipSwap);
    AddToolTip(g_app.hToolTip, g_app.hBtnBrowseRight, tr.tipBrowseRight);
    AddToolTip(g_app.hToolTip, g_app.hBtnCompare, tr.tipCompare);
    AddToolTip(g_app.hToolTip, g_app.hBtnShowL2R, tr.tipShowL2R);
    AddToolTip(g_app.hToolTip, g_app.hBtnShowR2L, tr.tipShowR2L);
    AddToolTip(g_app.hToolTip, g_app.hBtnShowDiff, tr.tipShowDiff);
    AddToolTip(g_app.hToolTip, g_app.hBtnShowEq, tr.tipShowEq);
    AddToolTip(g_app.hToolTip, g_app.hBtnShowDups, tr.tipShowDups);
    AddToolTip(g_app.hToolTip, g_app.hBtnShowSingles, tr.tipShowSingles);
    AddToolTip(g_app.hToolTip, g_app.hChkSubdirs, tr.tipSubdirs);
    AddToolTip(g_app.hToolTip, g_app.hChkAsymmetric, tr.tipAsymmetric);
    AddToolTip(g_app.hToolTip, g_app.hBtnSync, tr.tipSync);
    AddToolTip(g_app.hToolTip, g_app.hBtnPause, tr.tipPause);
    AddToolTip(g_app.hToolTip, g_app.hBtnCancel, tr.tipCancel);

    for (HWND ctrl : {
        g_app.hEditLeft, g_app.hBtnBrowseLeft, g_app.hBtnSwap, g_app.hEditRight, g_app.hBtnBrowseRight,
        g_app.hBtnCompare, g_app.hChkSubdirs, g_app.hChkAsymmetric,
        g_app.hBtnShowL2R, g_app.hBtnShowEq, g_app.hBtnShowDiff, g_app.hBtnShowR2L,
        g_app.hBtnShowDups, g_app.hBtnShowSingles, g_app.hBtnSync, g_app.hBtnPause, g_app.hBtnCancel,
        g_app.hLblExt, g_app.hBtnExtAll, g_app.hListView, g_app.hStatusLabel, g_app.hAcPopup
    }) {
        SendMessageW(ctrl, WM_SETFONT, reinterpret_cast<WPARAM>(g_app.hFont), TRUE);
    }

    DragAcceptFiles(hwnd, TRUE);
    DragAcceptFiles(g_app.hEditLeft, TRUE);
    DragAcceptFiles(g_app.hEditRight, TRUE);

    SetWindowSubclass(g_app.hEditLeft, PathEditSubclassProc, 1, 0);
    SetWindowSubclass(g_app.hEditRight, PathEditSubclassProc, 1, 0);
    SetWindowSubclass(g_app.hListView, ListViewSubclassProc, 1, 0);
    if (HWND hHdr = ListView_GetHeader(g_app.hListView)) {
        SetWindowSubclass(hHdr, HeaderSubclassProc, 1, 0);
    }
    SetWindowSubclass(g_app.hAcPopup, AutoCompleteListSubclassProc, 1, 0);
    SetWindowSubclass(g_app.hProgress, ProgressSubclassProc, 1, 0);
    for (HWND btn : {
        g_app.hBtnBrowseLeft, g_app.hBtnSwap, g_app.hBtnBrowseRight,
        g_app.hBtnCompare, g_app.hChkSubdirs, g_app.hChkAsymmetric,
        g_app.hBtnShowL2R, g_app.hBtnShowEq, g_app.hBtnShowDiff, g_app.hBtnShowR2L,
        g_app.hBtnShowDups, g_app.hBtnShowSingles, g_app.hBtnSync, g_app.hBtnPause, g_app.hBtnCancel, g_app.hBtnExtAll
    }) {
        SetWindowSubclass(btn, OwnerButtonSubclassProc, 1, 0);
    }

    UpdateStatusLabel();
}

void ApplyMainTheme() {
    const bool dark = g_app.darkMode;
    SetClassLongPtrW(
        g_app.hMain,
        GCLP_HBRBACKGROUND,
        reinterpret_cast<LONG_PTR>(dark ? g_app.hBrushDarkBg : g_app.hBrushLightBg));
    ApplyDwmDarkTitleBar(g_app.hMain, dark);

    ApplyUxTheme(g_app.hAcPopup, dark ? L"DarkMode_Explorer" : L"Explorer", nullptr);
    if (g_app.hToolTip && IsWindowVisible(g_app.hToolTip)) {
        InvalidateRect(g_app.hToolTip, nullptr, FALSE);
    }
    ApplyListViewTheme(g_app.hListView, dark);
    RedrawWindow(g_app.hMain, nullptr, nullptr, RDW_ERASE | RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_FRAME);
}

LRESULT CALLBACK MainWndProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    switch (uMsg) {
    case WM_CREATE:
        g_app.hMain = hwnd;
        CreateMainControls(hwnd);
        ApplyMainTheme();
        return 0;

    case WM_GETMINMAXINFO: {
        auto* mmi = reinterpret_cast<MINMAXINFO*>(lParam);
        mmi->ptMinTrackSize.x = ScaleDpi(820);
        mmi->ptMinTrackSize.y = ScaleDpi(470);
        return 0;
    }

    case WM_SIZE:
        HideAutoCompletePopup();
        HideCustomToolTip();
        LayoutControls();
        return 0;

    case WM_MOVE:
        HideAutoCompletePopup();
        HideCustomToolTip();
        return 0;

    case WM_ACTIVATE:
        if (LOWORD(wParam) == WA_INACTIVE) {
            HideCustomToolTip();
        }
        break;

    case WM_MOUSEMOVE: {
        // Allows tooltips to appear even on disabled child buttons (e.g., Pause/Cancel while idle)
        POINT pt{ static_cast<SHORT>(LOWORD(lParam)), static_cast<SHORT>(HIWORD(lParam)) };
        HWND hit = ChildWindowFromPointEx(hwnd, pt, CWP_SKIPINVISIBLE);
        if (hit && hit != hwnd && g_app.tipTexts.find(hit) != g_app.tipTexts.end()) {
            ScheduleCustomToolTip(hit);
        } else {
            HideCustomToolTip();
        }
        break;
    }

    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hwnd, &ps);
        PaintInputBoxFrame(hdc, g_app.rcEditLeftBox, g_app.hEditLeft);
        PaintInputBoxFrame(hdc, g_app.rcEditRightBox, g_app.hEditRight);

        // Subtle vertical dividers between toolbar logical groups
        if (g_app.toolbarDividerBottom > g_app.toolbarDividerTop) {
            const COLORREF divCol = g_app.darkMode ? RGB(67, 74, 89) : RGB(203, 210, 222);
            HPEN penDiv = CreatePen(PS_SOLID, 1, divCol);
            HGDIOBJ oldPen = SelectObject(hdc, penDiv);
            for (int dx : g_app.toolbarDividerX) {
                MoveToEx(hdc, dx, g_app.toolbarDividerTop, nullptr);
                LineTo(hdc, dx, g_app.toolbarDividerBottom);
            }
            SelectObject(hdc, oldPen);
            DeleteObject(penDiv);
        }

        EndPaint(hwnd, &ps);
        return 0;
    }

    case WM_LBUTTONDOWN: {
        POINT pt{ static_cast<SHORT>(LOWORD(lParam)), static_cast<SHORT>(HIWORD(lParam)) };
        if (PtInRect(&g_app.rcEditLeftBox, pt)) {
            SetFocus(g_app.hEditLeft);
            return 0;
        }
        if (PtInRect(&g_app.rcEditRightBox, pt)) {
            SetFocus(g_app.hEditRight);
            return 0;
        }
        break;
    }

    case WM_SETTINGCHANGE: {
        if (lParam != 0 && wcscmp(reinterpret_cast<LPCWSTR>(lParam), L"ImmersiveColorSet") == 0) {
            const bool newDark = IsWindowsDarkModeEnabled();
            if (newDark != g_app.darkMode) {
                g_app.darkMode = newDark;
                ApplyMainTheme();
            }
        }
        return 0;
    }

    case WM_DRAWITEM: {
        const auto* dis = reinterpret_cast<const DRAWITEMSTRUCT*>(lParam);
        if (dis && dis->CtlType == ODT_BUTTON) {
            DrawOwnerButton(dis);
            return TRUE;
        }
        break;
    }

    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN: {
        HDC hdc = reinterpret_cast<HDC>(wParam);
        if (g_app.darkMode) {
            SetBkMode(hdc, TRANSPARENT);
            SetBkColor(hdc, DARK_BG_COLOR);
            SetTextColor(hdc, DARK_TEXT_COLOR);
            return reinterpret_cast<LRESULT>(g_app.hBrushDarkBg);
        }
        SetBkMode(hdc, TRANSPARENT);
        SetBkColor(hdc, LIGHT_BG_COLOR);
        SetTextColor(hdc, LIGHT_TEXT_COLOR);
        return reinterpret_cast<LRESULT>(g_app.hBrushLightBg);
    }

    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORLISTBOX: {
        HDC hdc = reinterpret_cast<HDC>(wParam);
        if (g_app.darkMode) {
            SetBkColor(hdc, DARK_EDIT_COLOR);
            SetTextColor(hdc, DARK_TEXT_COLOR);
            return reinterpret_cast<LRESULT>(g_app.hBrushDarkEdit);
        }
        SetBkColor(hdc, LIGHT_EDIT_COLOR);
        SetTextColor(hdc, LIGHT_TEXT_COLOR);
        return reinterpret_cast<LRESULT>(g_app.hBrushLightEdit);
    }

    case WM_DROPFILES: {
        if (!g_app.isScanning.load() && !g_app.isSyncing.load()) {
            HDROP hDrop = reinterpret_cast<HDROP>(wParam);
            POINT pt{};
            DragQueryPoint(hDrop, &pt);
            RECT rc{};
            GetClientRect(hwnd, &rc);
            HWND target = (pt.x < (rc.right - rc.left) / 2) ? g_app.hEditLeft : g_app.hEditRight;
            HandleDropFiles(hDrop, target);
        } else {
            DragFinish(reinterpret_cast<HDROP>(wParam));
        }
        return 0;
    }

    case WM_TIMER: {
        if (wParam == TIMER_TOOLTIP_SHOW) {
            KillTimer(hwnd, TIMER_TOOLTIP_SHOW);
            if (g_app.hTipPending) {
                ShowCustomToolTipFor(g_app.hTipPending);
            }
            return 0;
        }
        if (wParam == TIMER_TOOLTIP_POLL) {
            if (!g_app.hTipTarget || !IsWindow(g_app.hTipTarget) || !IsWindowVisible(g_app.hTipTarget)) {
                HideCustomToolTip();
                return 0;
            }
            POINT cur{};
            GetCursorPos(&cur);
            RECT btnRc{};
            GetWindowRect(g_app.hTipTarget, &btnRc);
            if (!PtInRect(&btnRc, cur)) {
                HideCustomToolTip();
            }
            return 0;
        }
        const LangStrings& tr = Tr();
        if (wParam == TIMER_SCAN_UI && g_app.isScanning.load()) {
            const double sec = static_cast<double>(GetTickCount64() - g_app.scanStartTick) / 1000.0;
            g_app.scanMarqueePos = (g_app.scanMarqueePos + 6) % 101;
            wchar_t ov[32]{};
            swprintf_s(ov, L"%.1fs", sec);
            g_app.progressOverlayText = ov;

            if (!g_app.cancelScan.load()) {
                wchar_t sbuf[256]{};
                swprintf_s(sbuf, tr.statusScanningFmt,
                           sec,
                           g_app.scanFilesCount.load(std::memory_order_relaxed),
                           g_app.scanDirsCount.load(std::memory_order_relaxed));
                SetWindowTextW(g_app.hStatusLabel, sbuf);
            }
            InvalidateRect(g_app.hProgress, nullptr, FALSE);
            return 0;
        }
        if (wParam == TIMER_SYNC_UI && g_app.isSyncing.load()) {
            const uint64_t totalBytes = g_app.syncTotalBytes.load(std::memory_order_relaxed);
            const uint64_t bytesDone = std::min(totalBytes, g_app.syncBytesDone.load(std::memory_order_relaxed));
            const size_t filesDone = std::min(g_app.syncFilesTotal, g_app.syncFilesDone.load(std::memory_order_relaxed));
            const size_t filesTotal = g_app.syncFilesTotal;

            if (g_app.isPaused.load()) {
                int pct = 0;
                if (totalBytes > 0) {
                    pct = static_cast<int>((bytesDone * 100ULL) / totalBytes);
                } else if (filesTotal > 0) {
                    pct = static_cast<int>((filesDone * 100ULL) / filesTotal);
                }
                wchar_t ov[64]{};
                swprintf_s(ov, tr.overlayPausedFmt, pct);
                g_app.progressOverlayText = ov;

                if (!g_app.cancelSync.load()) {
                    const std::wstring doneStr = FormatBytesCompact(bytesDone);
                    const std::wstring totStr = FormatBytesCompact(totalBytes);
                    wchar_t sbuf[256]{};
                    swprintf_s(sbuf, tr.statusPausedFmt,
                               static_cast<int>(filesDone),
                               static_cast<int>(filesTotal),
                               doneStr.c_str(),
                               totStr.c_str());
                    SetWindowTextW(g_app.hStatusLabel, sbuf);
                }
                InvalidateRect(g_app.hProgress, nullptr, FALSE);
                return 0;
            }

            const ULONGLONG now = GetTickCount64();

            const ULONGLONG dtMs = (now >= g_app.syncLastTick) ? (now - g_app.syncLastTick) : 0;
            if (dtMs >= 200) {
                if (bytesDone >= g_app.syncLastBytes) {
                    const double instBps = (static_cast<double>(bytesDone - g_app.syncLastBytes) * 1000.0) / static_cast<double>(dtMs);
                    g_app.syncSmoothedBps = (g_app.syncSmoothedBps <= 1.0)
                        ? instBps
                        : (0.72 * g_app.syncSmoothedBps + 0.28 * instBps);
                }
                g_app.syncLastTick = now;
                g_app.syncLastBytes = bytesDone;
            }

            double overallAvgBps = 0.0;
            const ULONGLONG totalElapsedMs = (now >= g_app.syncStartTick) ? (now - g_app.syncStartTick) : 0;
            if (totalElapsedMs >= 800 && bytesDone > 0) {
                overallAvgBps = (static_cast<double>(bytesDone) * 1000.0) / static_cast<double>(totalElapsedMs);
            }

            const double displayRateBps = (g_app.syncSmoothedBps > 10.0) ? g_app.syncSmoothedBps : overallAvgBps;

            // Stabilize ETA: update once every ~1000ms and anchor firmly to cumulative overallAvgBps
            if (g_app.syncLastEtaTick == 0 || now >= g_app.syncLastEtaTick + 1000) {
                if (totalBytes > 0 && bytesDone >= totalBytes) {
                    g_app.syncSmoothedEtaSec = 0.0;
                    g_app.syncCachedEtaStr = L"0s";
                    g_app.syncLastEtaTick = now;
                } else if (totalElapsedMs < 1500 || bytesDone == 0) {
                    // Initial calibration window
                    g_app.syncCachedEtaStr = L"--";
                } else {
                    double effectiveEtaRate = overallAvgBps;
                    if (g_app.syncSmoothedBps > 10.0 && overallAvgBps > 0.0) {
                        const double floorRate = overallAvgBps * 0.45;
                        const double boundedInst = std::max(g_app.syncSmoothedBps, floorRate);
                        effectiveEtaRate = 0.65 * overallAvgBps + 0.35 * boundedInst;
                    }

                    if (effectiveEtaRate > 64.0 && totalBytes > bytesDone) {
                        const double rawRemSec = static_cast<double>(totalBytes - bytesDone) / effectiveEtaRate;
                        if (g_app.syncSmoothedEtaSec < 0.0) {
                            g_app.syncSmoothedEtaSec = rawRemSec;
                        } else {
                            const double elapsedSec = (g_app.syncLastEtaTick > 0 && now >= g_app.syncLastEtaTick)
                                ? static_cast<double>(now - g_app.syncLastEtaTick) / 1000.0
                                : 1.0;
                            const double expectedPrev = std::max(0.0, g_app.syncSmoothedEtaSec - elapsedSec);
                            // Dampen: 80% previous expectation + 20% newly computed
                            g_app.syncSmoothedEtaSec = 0.80 * expectedPrev + 0.20 * rawRemSec;
                        }
                        g_app.syncCachedEtaStr = FormatDurationCompact(static_cast<uint64_t>(g_app.syncSmoothedEtaSec + 0.5));
                    } else {
                        g_app.syncCachedEtaStr = L"--";
                    }
                    g_app.syncLastEtaTick = now;
                }
            }

            const std::wstring& etaStr = (!g_app.syncCachedEtaStr.empty()) ? g_app.syncCachedEtaStr : L"--";

            int pos = 0;
            int pct = 0;
            if (totalBytes > 0) {
                pos = static_cast<int>((bytesDone * 1000ULL) / totalBytes);
                pct = static_cast<int>((bytesDone * 100ULL) / totalBytes);
            } else if (filesTotal > 0) {
                pos = static_cast<int>((filesDone * 1000ULL) / filesTotal);
                pct = static_cast<int>((filesDone * 100ULL) / filesTotal);
            }

            wchar_t ov[64]{};
            if (etaStr != L"--" && pct < 100) {
                swprintf_s(ov, L"%d%% \u2022 %s", pct, etaStr.c_str());
            } else {
                swprintf_s(ov, L"%d%%", pct);
            }
            g_app.progressOverlayText = ov;

            if (!g_app.cancelSync.load()) {
                const std::wstring doneStr = FormatBytesCompact(bytesDone);
                const std::wstring totStr = FormatBytesCompact(totalBytes);
                const std::wstring rateStr = FormatRateCompact(displayRateBps);
                wchar_t sbuf[256]{};
                swprintf_s(sbuf, tr.statusSyncRateFmt,
                           static_cast<int>(filesDone),
                           static_cast<int>(filesTotal),
                           doneStr.c_str(),
                           totStr.c_str(),
                           rateStr.c_str(),
                           etaStr.c_str());
                SetWindowTextW(g_app.hStatusLabel, sbuf);
            }

            SendMessageW(g_app.hProgress, PBM_SETPOS, static_cast<WPARAM>(pos), 0);
            InvalidateRect(g_app.hProgress, nullptr, FALSE);
            return 0;
        }
        break;
    }

    case WM_COMMAND: {
        const int id = LOWORD(wParam);

        if (id >= IDC_EXT_BASE && id < IDC_EXT_BASE + static_cast<int>(g_app.extButtons.size())) {
            ExtButton& clicked = g_app.extButtons[static_cast<size_t>(id - IDC_EXT_BASE)];
            clicked.checked = !clicked.checked;
            InvalidateRect(clicked.hwnd, nullptr, FALSE);

            bool anyExtChecked = false;
            for (const auto& eb : g_app.extButtons) {
                if (eb.checked) {
                    anyExtChecked = true;
                    break;
                }
            }
            g_app.extAll = !anyExtChecked;
            InvalidateRect(g_app.hBtnExtAll, nullptr, FALSE);
            ApplyFilters();
            return 0;
        }

        switch (id) {
        case IDC_BTN_BROWSE_LEFT: {
            std::wstring picked;
            if (ShowCustomFolderPicker(hwnd, GetWindowTextStr(g_app.hEditLeft), picked)) {
                g_app.acSuppressChange = true;
                SetWindowTextW(g_app.hEditLeft, picked.c_str());
                g_app.acSuppressChange = false;
                SaveUserPreferences();
            }
            return 0;
        }
        case IDC_BTN_BROWSE_RIGHT: {
            std::wstring picked;
            if (ShowCustomFolderPicker(hwnd, GetWindowTextStr(g_app.hEditRight), picked)) {
                g_app.acSuppressChange = true;
                SetWindowTextW(g_app.hEditRight, picked.c_str());
                g_app.acSuppressChange = false;
                SaveUserPreferences();
            }
            return 0;
        }
        case IDC_BTN_SWAP: {
            std::wstring l = GetWindowTextStr(g_app.hEditLeft);
            std::wstring r = GetWindowTextStr(g_app.hEditRight);
            g_app.acSuppressChange = true;
            SetWindowTextW(g_app.hEditLeft, r.c_str());
            SetWindowTextW(g_app.hEditRight, l.c_str());
            g_app.acSuppressChange = false;
            return 0;
        }
        case IDC_BTN_COMPARE:
            StartCompare();
            return 0;
        case IDC_CHK_SUBDIRS:
            g_app.optSubdirs = !g_app.optSubdirs;
            InvalidateRect(g_app.hChkSubdirs, nullptr, FALSE);
            return 0;
        case IDC_CHK_ASYMMETRIC:
            g_app.optAsymmetric = !g_app.optAsymmetric;
            InvalidateRect(g_app.hChkAsymmetric, nullptr, FALSE);
            RecomputeAsymmetricActions();
            return 0;
        case IDC_BTN_SHOW_L2R:
            g_app.showL2R = !g_app.showL2R;
            InvalidateRect(g_app.hBtnShowL2R, nullptr, FALSE);
            ApplyFilters();
            return 0;
        case IDC_BTN_SHOW_EQ:
            g_app.showEq = !g_app.showEq;
            InvalidateRect(g_app.hBtnShowEq, nullptr, FALSE);
            ApplyFilters();
            return 0;
        case IDC_BTN_SHOW_DIFF:
            g_app.showDiff = !g_app.showDiff;
            InvalidateRect(g_app.hBtnShowDiff, nullptr, FALSE);
            ApplyFilters();
            return 0;
        case IDC_BTN_SHOW_R2L:
            g_app.showR2L = !g_app.showR2L;
            InvalidateRect(g_app.hBtnShowR2L, nullptr, FALSE);
            ApplyFilters();
            return 0;
        case IDC_BTN_SHOW_DUPS:
            g_app.showDups = !g_app.showDups;
            InvalidateRect(g_app.hBtnShowDups, nullptr, FALSE);
            ApplyFilters();
            return 0;
        case IDC_BTN_SHOW_SINGLES:
            g_app.showSingles = !g_app.showSingles;
            InvalidateRect(g_app.hBtnShowSingles, nullptr, FALSE);
            ApplyFilters();
            return 0;
        case IDC_BTN_EXT_ALL: {
            g_app.extAll = !g_app.extAll;
            if (g_app.extAll) {
                for (auto& eb : g_app.extButtons) {
                    if (eb.checked) {
                        eb.checked = false;
                        InvalidateRect(eb.hwnd, nullptr, FALSE);
                    }
                }
            } else {
                bool anyChecked = false;
                for (const auto& eb : g_app.extButtons) {
                    if (eb.checked) {
                        anyChecked = true;
                        break;
                    }
                }
                if (!anyChecked) {
                    g_app.extAll = true;
                }
            }
            InvalidateRect(g_app.hBtnExtAll, nullptr, FALSE);
            ApplyFilters();
            return 0;
        }
        case IDC_BTN_SYNC:
            StartSynchronize();
            return 0;
        case IDC_BTN_PAUSE:
            if (g_app.isSyncing.load() && !g_app.cancelSync.load()) {
                const bool nowPaused = !g_app.isPaused.load();
                if (nowPaused) {
                    g_app.syncPauseStartTick = GetTickCount64();
                    g_app.isPaused.store(true);
                    UpdateToolTipText(g_app.hToolTip, g_app.hBtnPause, Tr().tipResume);
                } else {
                    const ULONGLONG now = GetTickCount64();
                    if (g_app.syncPauseStartTick > 0 && now >= g_app.syncPauseStartTick) {
                        const ULONGLONG delta = now - g_app.syncPauseStartTick;
                        g_app.syncStartTick += delta;
                        g_app.syncLastTick += delta;
                        if (g_app.syncLastEtaTick > 0) {
                            g_app.syncLastEtaTick += delta;
                        }
                    }
                    g_app.syncPauseStartTick = 0;
                    g_app.isPaused.store(false);
                    g_app.syncPauseCv.notify_all();
                    UpdateToolTipText(g_app.hToolTip, g_app.hBtnPause, Tr().tipPause);
                }
                InvalidateRect(g_app.hBtnPause, nullptr, FALSE);
                InvalidateRect(g_app.hProgress, nullptr, FALSE);
            }
            return 0;
        case IDC_BTN_CANCEL:
            if (g_app.isScanning.load()) {
                g_app.cancelScan.store(true);
                EnableWindow(g_app.hBtnCancel, FALSE);
                SetWindowTextW(g_app.hStatusLabel, Tr().statusCancellingScan);
                InvalidateRect(g_app.hBtnCancel, nullptr, FALSE);
            } else if (g_app.isSyncing.load()) {
                g_app.cancelSync.store(true);
                g_app.isPaused.store(false);
                g_app.syncPauseCv.notify_all();
                EnableWindow(g_app.hBtnPause, FALSE);
                EnableWindow(g_app.hBtnCancel, FALSE);
                SetWindowTextW(g_app.hStatusLabel, Tr().statusCancelling);
                InvalidateRect(g_app.hBtnPause, nullptr, FALSE);
                InvalidateRect(g_app.hBtnCancel, nullptr, FALSE);
            }
            return 0;
        }
        break;
    }

    case WM_NOTIFY: {
        const auto* nm = reinterpret_cast<NMHDR*>(lParam);
        if (nm->idFrom == IDC_LISTVIEW) {
            switch (nm->code) {
            case LVN_GETDISPINFO: {
                auto* di = reinterpret_cast<NMLVDISPINFO*>(lParam);
                const size_t row = static_cast<size_t>(di->item.iItem);
                if ((di->item.mask & LVIF_TEXT) != 0 &&
                    di->item.pszText != nullptr &&
                    di->item.cchTextMax > 0 &&
                    row < g_app.filteredIndices.size())
                {
                    const CompareItem& item = g_app.allItems[g_app.filteredIndices[row]];
                    const wchar_t* text = L"";
                    switch (di->item.iSubItem) {
                    case 0: text = item.leftName.c_str(); break;
                    case 1: text = item.leftSizeStr.c_str(); break;
                    case 2: text = item.leftDateStr.c_str(); break;
                    case 3: text = ActionToText(item.action); break;
                    case 4: text = item.rightDateStr.c_str(); break;
                    case 5: text = item.rightSizeStr.c_str(); break;
                    case 6: text = item.rightName.c_str(); break;
                    }
                    wcsncpy_s(di->item.pszText, static_cast<size_t>(di->item.cchTextMax), text, _TRUNCATE);
                }
                return 0;
            }
            case NM_CUSTOMDRAW:
                return HandleListViewCustomDraw(reinterpret_cast<NMLVCUSTOMDRAW*>(lParam));

            case NM_CLICK: {
                if (!g_app.isScanning.load() && !g_app.isSyncing.load()) {
                    const auto* ia = reinterpret_cast<NMITEMACTIVATE*>(lParam);
                    if (ia->iItem >= 0) {
                        CycleRowAction(ia->iItem);
                        UpdateStatusLabel();
                    }
                }
                return 0;
            }
            case LVN_COLUMNCLICK: {
                const auto* nmlv = reinterpret_cast<NMLISTVIEW*>(lParam);
                if (g_app.sortCol == nmlv->iSubItem) {
                    g_app.sortAsc = !g_app.sortAsc;
                } else {
                    g_app.sortCol = nmlv->iSubItem;
                    g_app.sortAsc = true;
                }
                SortFilteredIndices();
                InvalidateRect(g_app.hListView, nullptr, FALSE);
                InvalidateRect(ListView_GetHeader(g_app.hListView), nullptr, FALSE);
                return 0;
            }
            }
        }
        break;
    }

    case WM_APP_AC_RESULTS: {
        std::unique_ptr<AutoCompleteResult> res(reinterpret_cast<AutoCompleteResult*>(lParam));
        if (res && res->generation == g_app.acGen.load(std::memory_order_relaxed)) {
            if (res->tabTriggered) {
                HandleTabAutoCompleteResult(res->targetEdit, std::move(res->suggestions));
            } else {
                ShowAutoCompleteResults(res->targetEdit, std::move(res->suggestions));
            }
        }
        return 0;
    }

    case WM_APP_SCAN_DONE: {
        KillTimer(hwnd, TIMER_SCAN_UI);
        g_app.scanMarqueeActive = false;
        g_app.progressOverlayText.clear();
        SendMessageW(g_app.hProgress, PBM_SETPOS, 0, 0);
        InvalidateRect(g_app.hProgress, nullptr, FALSE);

        std::unique_ptr<ScanResult> res(reinterpret_cast<ScanResult*>(lParam));
        if (g_app.workerThread.joinable()) {
            g_app.workerThread.join();
        }
        g_app.isScanning.store(false);
        SetUiBusy(false, false);

        if (res && res->cancelled) {
            SetWindowTextW(g_app.hStatusLabel, Tr().statusScanCancelled);
            return 0;
        }

        if (!res || !res->success) {
            const LangStrings& tr = Tr();
            const std::wstring err = res ? res->errorMessage : tr.msgUnknownScanErr;
            SetWindowTextW(g_app.hStatusLabel, err.c_str());
            MessageBoxW(hwnd, err.c_str(), tr.msgScanErrTitle, MB_ICONERROR | MB_OK);
            return 0;
        }

        g_app.currentLeftMissing = res->leftMissing;
        g_app.currentRightMissing = res->rightMissing;
        g_app.allItems = std::move(res->items);
        g_app.lastScanMs = res->elapsedMs;
        RebuildExtensionBar(res->uniqueExts);
        ApplyFilters();
        return 0;
    }

    case WM_APP_SYNC_DONE: {
        KillTimer(hwnd, TIMER_SYNC_UI);
        g_app.progressOverlayText.clear();
        SendMessageW(g_app.hProgress, PBM_SETPOS, 0, 0);
        InvalidateRect(g_app.hProgress, nullptr, FALSE);

        if (g_app.workerThread.joinable()) {
            g_app.workerThread.join();
        }
        g_app.isSyncing.store(false);
        SetUiBusy(false, false);

        SyncSummary summary;
        {
            std::lock_guard<std::mutex> lk(g_app.syncSummaryMutex);
            summary = g_app.lastSyncSummary;
        }

        if (summary.errorCount > 0) {
            const LangStrings& tr = Tr();
            wchar_t hdr[128]{};
            swprintf_s(hdr, tr.msgSyncWarnFmt, summary.errorCount);
            std::wstring errText(hdr);
            for (const auto& e : summary.errors) {
                errText += L"- " + e + L"\n";
            }
            MessageBoxW(hwnd, errText.c_str(), tr.msgSyncWarnTitle, MB_ICONWARNING | MB_OK);
        }

        StartCompare();
        return 0;
    }

    case WM_KEYDOWN:
        if (wParam == VK_F5) {
            StartCompare();
            return 0;
        }
        break;

    case WM_CLOSE:
        if (g_app.isScanning.load()) {
            g_app.cancelScan.store(true);
            DestroyWindow(hwnd);
            return 0;
        }
        if (g_app.isSyncing.load()) {
            if (MessageBoxW(hwnd, Tr().msgConfirmCancelSync, L"TwinDisk", MB_YESNO | MB_ICONQUESTION) == IDYES) {
                g_app.cancelSync.store(true);
                g_app.isPaused.store(false);
                g_app.syncPauseCv.notify_all();
            }
            return 0;
        }
        DestroyWindow(hwnd);
        return 0;

    case WM_DESTROY:
        g_app.isClosing.store(true, std::memory_order_relaxed);
        g_app.acGen.fetch_add(1, std::memory_order_relaxed);
        KillTimer(hwnd, TIMER_SCAN_UI);
        KillTimer(hwnd, TIMER_SYNC_UI);
        g_app.cancelScan.store(true);
        g_app.cancelSync.store(true);
        g_app.isPaused.store(false);
        g_app.syncPauseCv.notify_all();
        if (g_app.workerThread.joinable()) {
            g_app.workerThread.join();
        }
        SaveUserPreferences();
        HideAutoCompletePopup();
        HideCustomToolTip();
        if (g_app.hToolTip) {
            DestroyWindow(g_app.hToolTip);
            g_app.hToolTip = nullptr;
        }
        g_app.tipTexts.clear();
        RemoveWindowSubclass(g_app.hEditLeft, PathEditSubclassProc, 1);
        RemoveWindowSubclass(g_app.hEditRight, PathEditSubclassProc, 1);
        RemoveWindowSubclass(g_app.hListView, ListViewSubclassProc, 1);
        RemoveWindowSubclass(g_app.hAcPopup, AutoCompleteListSubclassProc, 1);
        RemoveWindowSubclass(g_app.hProgress, ProgressSubclassProc, 1);
        for (HWND btn : {
            g_app.hBtnBrowseLeft, g_app.hBtnSwap, g_app.hBtnBrowseRight,
            g_app.hBtnCompare, g_app.hChkSubdirs, g_app.hChkAsymmetric,
            g_app.hBtnShowL2R, g_app.hBtnShowEq, g_app.hBtnShowDiff, g_app.hBtnShowR2L,
            g_app.hBtnShowDups, g_app.hBtnShowSingles, g_app.hBtnSync, g_app.hBtnPause, g_app.hBtnCancel, g_app.hBtnExtAll
        }) {
            RemoveWindowSubclass(btn, OwnerButtonSubclassProc, 1);
        }
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, uMsg, wParam, lParam);
}

void EnableDpiAwareness() {
    using SetDpiCtxFn = BOOL(WINAPI*)(HANDLE);
    HMODULE hUser32 = GetModuleHandleW(L"user32.dll");
    if (hUser32) {
        auto fn = reinterpret_cast<SetDpiCtxFn>(
            reinterpret_cast<void*>(GetProcAddress(hUser32, "SetProcessDpiAwarenessContext")));
        if (fn) {
            if (fn(reinterpret_cast<HANDLE>(static_cast<INT_PTR>(-4)))) {
                return;
            }
        }
    }
    SetProcessDPIAware();
}

} // namespace

// -----------------------------------------------------------------------------
// WinMain Entry Point
// -----------------------------------------------------------------------------
int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE /*hPrevInstance*/, PWSTR /*pCmdLine*/, int nCmdShow) {
    EnableDpiAwareness();
    InitUxThemeDarkSupport();

    INITCOMMONCONTROLSEX icc{};
    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_LISTVIEW_CLASSES | ICC_TREEVIEW_CLASSES | ICC_PROGRESS_CLASS | ICC_STANDARD_CLASSES | ICC_BAR_CLASSES;
    InitCommonControlsEx(&icc);

    ULONG_PTR gdipToken = 0;
    Gdiplus::GdiplusStartupInput gdipInput;
    Gdiplus::GdiplusStartup(&gdipToken, &gdipInput, nullptr);

    g_app.hInst = hInstance;
    g_app.lang = DetectSystemLanguage();
    g_app.darkMode = IsWindowsDarkModeEnabled();

    std::vector<std::wstring> cliPaths;
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv) {
        for (int i = 1; i < argc; ++i) {
            const std::wstring arg(argv[i]);
            if (StartsWithOrdinalCI(arg, L"--lang=") || StartsWithOrdinalCI(arg, L"/lang:") || StartsWithOrdinalCI(arg, L"/lang=")) {
                const size_t sep = arg.find_first_of(L"=:");
                if (sep != std::wstring::npos) {
                    Lang parsed = g_app.lang;
                    if (TryParseLangCode(arg.substr(sep + 1), parsed)) {
                        g_app.lang = parsed;
                    }
                }
            } else if ((CompareOrdinalCI(arg, L"--lang") == 0 || CompareOrdinalCI(arg, L"-l") == 0 || CompareOrdinalCI(arg, L"/l") == 0) &&
                       (i + 1 < argc))
            {
                Lang parsed = g_app.lang;
                if (TryParseLangCode(argv[++i], parsed)) {
                    g_app.lang = parsed;
                }
            } else if (!arg.empty() && arg[0] != L'-' && arg[0] != L'/') {
                cliPaths.push_back(TrimPath(arg));
            }
        }
        LocalFree(argv);
    }

    std::wstring savedLeft;
    std::wstring savedRight;
    LoadUserPreferences(savedLeft, savedRight);

    g_app.hBrushDarkBg = CreateSolidBrush(DARK_BG_COLOR);
    g_app.hBrushDarkEdit = CreateSolidBrush(DARK_EDIT_COLOR);
    g_app.hBrushDarkRowAlt = CreateSolidBrush(DARK_ROW_ALT_COLOR);
    g_app.hBrushLightBg = CreateSolidBrush(LIGHT_BG_COLOR);
    g_app.hBrushLightEdit = CreateSolidBrush(LIGHT_EDIT_COLOR);

    g_app.hIconBig = reinterpret_cast<HICON>(LoadImageW(
        hInstance, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON,
        GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_DEFAULTCOLOR));
    g_app.hIconSmall = reinterpret_cast<HICON>(LoadImageW(
        hInstance, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON,
        GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR));
    if (!g_app.hIconBig) {
        g_app.hIconBig = LoadIconW(nullptr, IDI_APPLICATION);
    }
    if (!g_app.hIconSmall) {
        g_app.hIconSmall = g_app.hIconBig;
    }

    HDC hdcScreen = GetDC(nullptr);
    g_app.dpi = GetDeviceCaps(hdcScreen, LOGPIXELSY);
    ReleaseDC(nullptr, hdcScreen);

    const int fontHeight = -MulDiv(9, g_app.dpi, 72);
    g_app.hFont = CreateFontW(
        fontHeight, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    g_app.hFontBold = CreateFontW(
        fontHeight, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");

    WNDCLASSEXW wcMain{};
    wcMain.cbSize = sizeof(wcMain);
    wcMain.lpfnWndProc = MainWndProc;
    wcMain.hInstance = hInstance;
    wcMain.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wcMain.hIcon = g_app.hIconBig;
    wcMain.hIconSm = g_app.hIconSmall;
    wcMain.hbrBackground = g_app.darkMode ? g_app.hBrushDarkBg : g_app.hBrushLightBg;
    wcMain.lpszClassName = MAIN_WND_CLASS;
    RegisterClassExW(&wcMain);

    WNDCLASSEXW wcPicker{};
    wcPicker.cbSize = sizeof(wcPicker);
    wcPicker.lpfnWndProc = FolderPickerWndProc;
    wcPicker.hInstance = hInstance;
    wcPicker.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wcPicker.hIcon = g_app.hIconBig;
    wcPicker.hIconSm = g_app.hIconSmall;
    wcPicker.hbrBackground = g_app.darkMode ? g_app.hBrushDarkBg : g_app.hBrushLightBg;
    wcPicker.lpszClassName = PICKER_WND_CLASS;
    RegisterClassExW(&wcPicker);

    WNDCLASSEXW wcTip{};
    wcTip.cbSize = sizeof(wcTip);
    wcTip.lpfnWndProc = CustomToolTipWndProc;
    wcTip.hInstance = hInstance;
    wcTip.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wcTip.lpszClassName = TOOLTIP_WND_CLASS;
    RegisterClassExW(&wcTip);

    const std::wstring windowTitle = std::wstring(L"TwinDisk v") + TWINDISK_VERSION_STR + L" - " + Tr().appSubtitle;

    HWND hMain = CreateWindowExW(
        0,
        MAIN_WND_CLASS,
        windowTitle.c_str(),
        WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
        CW_USEDEFAULT, CW_USEDEFAULT,
        ScaleDpi(1060), ScaleDpi(660),
        nullptr, nullptr, hInstance, nullptr);

    if (!hMain) return 1;

    const std::wstring initLeft = !cliPaths.empty() ? cliPaths[0] : savedLeft;
    const std::wstring initRight = (cliPaths.size() >= 2) ? cliPaths[1] : savedRight;
    if (!initLeft.empty()) {
        g_app.acSuppressChange = true;
        SetWindowTextW(g_app.hEditLeft, initLeft.c_str());
        g_app.acSuppressChange = false;
    }
    if (!initRight.empty()) {
        g_app.acSuppressChange = true;
        SetWindowTextW(g_app.hEditRight, initRight.c_str());
        g_app.acSuppressChange = false;
    }

    ShowWindow(hMain, nCmdShow);
    UpdateWindow(hMain);

    if (cliPaths.size() >= 2) {
        StartCompare();
    }

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_F5) {
            StartCompare();
            continue;
        }
        if (!IsDialogMessageW(hMain, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    if (g_app.hFont) DeleteObject(g_app.hFont);
    if (g_app.hFontBold) DeleteObject(g_app.hFontBold);
    if (g_app.hBrushDarkBg) DeleteObject(g_app.hBrushDarkBg);
    if (g_app.hBrushDarkEdit) DeleteObject(g_app.hBrushDarkEdit);
    if (g_app.hBrushDarkRowAlt) DeleteObject(g_app.hBrushDarkRowAlt);
    if (g_app.hBrushLightBg) DeleteObject(g_app.hBrushLightBg);
    if (g_app.hBrushLightEdit) DeleteObject(g_app.hBrushLightEdit);
    if (gdipToken) Gdiplus::GdiplusShutdown(gdipToken);
    return static_cast<int>(msg.wParam);
}
