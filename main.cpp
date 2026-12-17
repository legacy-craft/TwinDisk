// TwinDisk - Native Win32 C++20 Single-Folder Synchronizer (VPN/SMB Optimized)
// License: GNU General Public License v3.0 (GPLv3)
// Compile (MSVC x64):
//   cl.exe /std:c++20 /O2 /W4 /EHsc /DUNICODE /D_UNICODE main.cpp /Fe:TwinDisk.exe /link /SUBSYSTEM:WINDOWS user32.lib gdi32.lib comctl32.lib shell32.lib advapi32.lib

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
#include <shellapi.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <cwctype>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

#pragma comment(linker, "/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "advapi32.lib")

namespace {

// -----------------------------------------------------------------------------
// Constants & Control IDs
// -----------------------------------------------------------------------------
constexpr WORD    IDI_APP_ICON       = 101;
constexpr wchar_t MAIN_WND_CLASS[]   = L"TwinDiskMainWindowClass";
constexpr wchar_t PICKER_WND_CLASS[] = L"TwinDiskFolderPickerClass";
constexpr wchar_t REG_SUBKEY[]       = L"Software\\TwinDisk";
constexpr wchar_t REG_VAL_LANG[]     = L"Language";

constexpr uint64_t FILETIME_TOLERANCE_2S  = 20000000ULL; // 2 seconds in 100ns units
constexpr uint64_t NO_BUFFERING_THRESHOLD = 10ULL * 1024ULL * 1024ULL; // 10 MB
constexpr size_t   COPY_WORKER_THREADS    = 4;

constexpr UINT WM_APP_SCAN_DONE     = WM_APP + 1;
constexpr UINT WM_APP_SYNC_PROGRESS = WM_APP + 2;
constexpr UINT WM_APP_SYNC_DONE     = WM_APP + 3;
constexpr UINT WM_APP_AC_RESULTS    = WM_APP + 4;

constexpr UINT_PTR TIMER_AUTOCOMPLETE = 5001;

enum ControlId : int {
    IDC_EDIT_LEFT = 1001,
    IDC_BTN_BROWSE_LEFT,
    IDC_BTN_SWAP,
    IDC_EDIT_RIGHT,
    IDC_BTN_BROWSE_RIGHT,
    IDC_CMB_LANG,
    IDC_BTN_COMPARE,
    IDC_CHK_ASYMMETRIC,
    IDC_GRP_SHOW,
    IDC_BTN_SHOW_L2R,
    IDC_BTN_SHOW_EQ,
    IDC_BTN_SHOW_DIFF,
    IDC_BTN_SHOW_R2L,
    IDC_BTN_SHOW_DUPS,
    IDC_BTN_SHOW_SINGLES,
    IDC_BTN_SYNC,
    IDC_BTN_CLOSE,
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
    const wchar_t* nativeName;
    const wchar_t* appSubtitle;
    const wchar_t* btnCompare;
    const wchar_t* chkAsymmetric;
    const wchar_t* grpShow;
    const wchar_t* showL2R;
    const wchar_t* showEq;
    const wchar_t* showDiff;
    const wchar_t* showR2L;
    const wchar_t* showDups;
    const wchar_t* showSingles;
    const wchar_t* btnSync;
    const wchar_t* btnClose;
    const wchar_t* btnCancel;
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
    const wchar_t* statusScanning;
    const wchar_t* statusSyncingInit;
    const wchar_t* statusCancelling;
    const wchar_t* statusSummaryFmt;
    const wchar_t* statusProgressFmt;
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
    const wchar_t* errDeleteCodeFmt;
    // Folder Picker
    const wchar_t* pkTitle;
    const wchar_t* pkGo;
    const wchar_t* pkUp;
    const wchar_t* pkColName;
    const wchar_t* pkColType;
    const wchar_t* pkParentLabel;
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
};

constexpr std::array<LangStrings, static_cast<size_t>(Lang::COUNT)> kLangTable = {{
    // EN - English
    {
        L"en", L"English",
        L"Folder Synchronizer",
        L"Compare (F5)",
        L"Asymmetric (Mirror: delete orphans on right)",
        L"Show:",
        L"     L->R",
        L"     Equal",
        L"     Diff",
        L"     R->L",
        L"Duplicates",
        L"Singles",
        L"Synchronize",
        L"Close",
        L"Cancel",
        L"Extensions:",
        L"All",
        L"No ext.",
        L"Name (L)", L"Size (L)", L"Date (L)", L"Action", L"Date (R)", L"Size (R)", L"Name (R)",
        L"Ignore",
        L"Ready - Type (Tab autocomplete), drop, or pick two folders and press Compare (F5)",
        L"Scanning folders in parallel...",
        L"Synchronizing (4 parallel threads)...",
        L"Cancelling synchronization...",
        L"Ready - %zu files compared in %llu ms (Identical: %zu, Different: %zu, Left only: %zu, Right only: %zu) | Visible: %zu | %zu selected for sync",
        L"Synchronizing: %d / %d files completed...",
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
        L"Delete error (%lu): %s",
        L"Select Folder",
        L"Go",
        L"Up (..)",
        L"Name / Drive",
        L"Type",
        L"Parent folder",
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
        L"Please select a valid folder."
    },
    // FR - Français
    {
        L"fr", L"Français",
        L"Synchronisation de Dossiers",
        L"Comparer (F5)",
        L"Asymétrique (Miroir : supprimer orphelins à droite)",
        L"Afficher :",
        L"     G->D",
        L"     Égaux",
        L"     Diff.",
        L"     D->G",
        L"Doublons",
        L"Uniques",
        L"Synchroniser",
        L"Fermer",
        L"Annuler",
        L"Extensions :",
        L"Toutes",
        L"Sans ext.",
        L"Nom (G)", L"Taille (G)", L"Date (G)", L"Action", L"Date (D)", L"Taille (D)", L"Nom (D)",
        L"Ignorer",
        L"Prêt - Saisissez (Tab), déposez ou choisissez deux dossiers puis Comparer (F5)",
        L"Analyse parallèle des dossiers en cours...",
        L"Synchronisation en cours (4 threads parallèles)...",
        L"Annulation de la synchronisation...",
        L"Prêt - %zu fichiers comparés en %llu ms (Identiques : %zu, Différents : %zu, Gauche seul : %zu, Droite seul : %zu) | Visibles : %zu | %zu sélectionnés",
        L"Synchronisation : %d / %d fichiers terminés...",
        L"Veuillez saisir les deux chemins (Gauche et Droite) avant de comparer.",
        L"Les deux dossiers sélectionnés sont identiques. Choisissez deux dossiers distincts.",
        L"Aucun fichier visible avec une action active (->, <-, X) à synchroniser.",
        L"Confirmer la synchronisation",
        L"Synchroniser les %zu fichiers actuellement visibles et filtrés ?\n\n  -> Copier Gauche -> Droite : %zu\n  <- Copier Droite -> Gauche : %zu\n  X  Supprimer à Droite (Miroir) : %zu",
        L"TwinDisk - Erreur d'analyse",
        L"Erreur inconnue lors de l'analyse.",
        L"TwinDisk - Avertissements",
        L"Synchronisation terminée avec %zu erreurs :\n\n",
        L"Synchronisation en cours. Annuler et fermer ?",
        L"Dossier introuvable ou inaccessible : ",
        L"Erreur d'analyse (%lu) : %s",
        L"Erreur d'énumération (%lu) : %s",
        L"Opération annulée : ",
        L"Erreur de copie (%lu) : %s",
        L"Erreur de suppression (%lu) : %s",
        L"Sélectionner un dossier",
        L"Aller",
        L"Haut (..)",
        L"Nom / Lecteur",
        L"Type",
        L"Dossier parent",
        L"Disque local",
        L"Lecteur réseau (SMB)",
        L"Lecteur amovible",
        L"Lecteur optique",
        L"Disque RAM",
        L"Lecteur",
        L"Dossier",
        L"Dossier sélectionné : ",
        L"(sélectionnez un lecteur)",
        L"Sélectionner",
        L"Annuler",
        L"Veuillez sélectionner un dossier valide."
    },
    // IT - Italiano
    {
        L"it", L"Italiano",
        L"Sincronizzazione Cartelle",
        L"Confronta (F5)",
        L"Asimmetrico (Mirror: elimina orfani a Dx)",
        L"Mostra:",
        L"     Sx->Dx",
        L"     Identici",
        L"     Diversi",
        L"     Dx->Sx",
        L"Duplicati",
        L"Singoli",
        L"Sincronizza",
        L"Chiudi",
        L"Annulla",
        L"Estensioni:",
        L"Tutte",
        L"Senza est.",
        L"Nome Sx", L"Dim. Sx", L"Data Sx", L"Azione", L"Data Dx", L"Dim. Dx", L"Nome Dx",
        L"Ignora",
        L"Pronto - Scrivi (Tab autocompleta), trascina o seleziona due cartelle e premi Confronta (F5)",
        L"Scansione parallela delle cartelle in corso...",
        L"Sincronizzazione in corso (4 thread paralleli)...",
        L"Annullamento sincronizzazione in corso...",
        L"Pronto - %zu file confrontati in %llu ms (Identici: %zu, Diversi: %zu, Solo Sx: %zu, Solo Dx: %zu) | Visibili: %zu | %zu selezionati per la sincronizzazione",
        L"Sincronizzazione in corso: %d / %d file completati...",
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
        L"Errore eliminazione (%lu): %s",
        L"Seleziona Cartella",
        L"Vai",
        L"Su (..)",
        L"Nome / Unità",
        L"Tipo",
        L"Cartella superiore",
        L"Disco locale",
        L"Unità di rete (SMB)",
        L"Unità rimovibile",
        L"Unità ottica",
        L"Disco RAM",
        L"Unità",
        L"Cartella",
        L"Cartella selezionata: ",
        L"(seleziona un'unità)",
        L"Seleziona cartella",
        L"Annulla",
        L"Seleziona una cartella valida."
    },
    // ES - Español
    {
        L"es", L"Español",
        L"Sincronización de Carpetas",
        L"Comparar (F5)",
        L"Asimétrico (Espejo: eliminar huérfanos a la Der.)",
        L"Mostrar:",
        L"     Iz->De",
        L"     Iguales",
        L"     Dif.",
        L"     De->Iz",
        L"Duplicados",
        L"Únicos",
        L"Sincronizar",
        L"Cerrar",
        L"Cancelar",
        L"Extensiones:",
        L"Todas",
        L"Sin ext.",
        L"Nombre (Iz)", L"Tamaño (Iz)", L"Fecha (Iz)", L"Acción", L"Fecha (De)", L"Tamaño (De)", L"Nombre (De)",
        L"Ignorar",
        L"Listo - Escriba (Tab autocompleta), arrastre o elija dos carpetas y pulse Comparar (F5)",
        L"Escaneando carpetas en paralelo...",
        L"Sincronizando (4 hilos en paralelo)...",
        L"Cancelando sincronización...",
        L"Listo - %zu archivos comparados en %llu ms (Idénticos: %zu, Diferentes: %zu, Solo Izq.: %zu, Solo Der.: %zu) | Visibles: %zu | %zu seleccionados",
        L"Sincronizando: %d / %d archivos completados...",
        L"Introduzca ambas rutas (Izquierda y Derecha) antes de comparar.",
        L"Las dos carpetas seleccionadas son iguales. Elija dos carpetas distintas.",
        L"No hay archivos visibles con una acción activa (->, <-, X) para sincronizar.",
        L"Confirmar sincronización",
        L"¿Sincronizar los %zu archivos actualmente visibles y filtrados?\n\n  -> Copiar Izq. -> Der.: %zu\n  <- Copiar Der. -> Izq.: %zu\n  X  Eliminar en Der. (Espejo): %zu",
        L"TwinDisk - Error de escaneo",
        L"Error desconocido durante el escaneo.",
        L"TwinDisk - Avisos de sincronización",
        L"Sincronización completada con %zu errores:\n\n",
        L"Sincronización en curso. ¿Cancelar y cerrar?",
        L"Carpeta no encontrada o inaccesible: ",
        L"Error de escaneo (%lu): %s",
        L"Error de enumeración (%lu): %s",
        L"Operación cancelada: ",
        L"Error de copia (%lu): %s",
        L"Error al eliminar (%lu): %s",
        L"Seleccionar carpeta",
        L"Ir",
        L"Subir (..)",
        L"Nombre / Unidad",
        L"Tipo",
        L"Carpeta superior",
        L"Disco local",
        L"Unidad de red (SMB)",
        L"Unidad extraíble",
        L"Unidad óptica",
        L"Disco RAM",
        L"Unidad",
        L"Carpeta",
        L"Carpeta seleccionada: ",
        L"(seleccione una unidad)",
        L"Seleccionar carpeta",
        L"Cancelar",
        L"Seleccione una carpeta válida."
    },
    // DE - Deutsch
    {
        L"de", L"Deutsch",
        L"Ordner-Synchronisierung",
        L"Vergleichen (F5)",
        L"Asymmetrisch (Spiegeln: Verwaiste rechts löschen)",
        L"Anzeigen:",
        L"     L->R",
        L"     Gleich",
        L"     Ungl.",
        L"     R->L",
        L"Duplikate",
        L"Einzelne",
        L"Synchronisieren",
        L"Schließen",
        L"Abbrechen",
        L"Erweiterungen:",
        L"Alle",
        L"Ohne Erw.",
        L"Name (L)", L"Größe (L)", L"Datum (L)", L"Aktion", L"Datum (R)", L"Größe (R)", L"Name (R)",
        L"Ignorieren",
        L"Bereit - Pfad eingeben (Tab), hineinziehen oder Ordner wählen und Vergleichen (F5)",
        L"Ordner werden parallel gescannt...",
        L"Synchronisierung läuft (4 parallele Threads)...",
        L"Synchronisierung wird abgebrochen...",
        L"Bereit - %zu Dateien in %llu ms verglichen (Gleich: %zu, Ungleich: %zu, Nur L: %zu, Nur R: %zu) | Sichtbar: %zu | %zu ausgewählt",
        L"Synchronisiere: %d / %d Dateien abgeschlossen...",
        L"Bitte geben Sie vor dem Vergleich beide Ordnerpfade (Links und Rechts) an.",
        L"Die beiden gewählten Ordner sind identisch. Bitte wählen Sie zwei verschiedene Ordner.",
        L"Keine sichtbaren Dateien mit aktiver Aktion (->, <-, X) zum Synchronisieren.",
        L"Synchronisierung bestätigen",
        L"Die %zu aktuell sichtbaren und gefilterten Dateien synchronisieren?\n\n  -> Kopieren Links -> Rechts: %zu\n  <- Kopieren Rechts -> Links: %zu\n  X  Rechts löschen (Spiegeln): %zu",
        L"TwinDisk - Scanfehler",
        L"Unbekannter Fehler beim Scannen.",
        L"TwinDisk - Hinweise",
        L"Synchronisierung mit %zu Fehlern abgeschlossen:\n\n",
        L"Synchronisierung läuft. Abbrechen und schließen?",
        L"Ordner nicht gefunden oder nicht erreichbar: ",
        L"Scanfehler (%lu): %s",
        L"Auflistungsfehler (%lu): %s",
        L"Vorgang abgebrochen: ",
        L"Kopierfehler (%lu): %s",
        L"Löschfehler (%lu): %s",
        L"Ordner auswählen",
        L"Öffnen",
        L"Hoch (..)",
        L"Name / Laufwerk",
        L"Typ",
        L"Übergeordneter Ordner",
        L"Lokaler Datenträger",
        L"Netzlaufwerk (SMB)",
        L"Wechseldatenträger",
        L"Optisches Laufwerk",
        L"RAM-Laufwerk",
        L"Laufwerk",
        L"Ordner",
        L"Ausgewählter Ordner: ",
        L"(Laufwerk wählen)",
        L"Ordner wählen",
        L"Abbrechen",
        L"Bitte wählen Sie einen gültigen Ordner."
    },
    // SV - Svenska
    {
        L"sv", L"Svenska",
        L"Mappsynkronisering",
        L"Jämför (F5)",
        L"Asymmetrisk (Spegla: ta bort överblivna till höger)",
        L"Visa:",
        L"     V->H",
        L"     Lika",
        L"     Olika",
        L"     H->V",
        L"Dubbletter",
        L"Ensamma",
        L"Synkronisera",
        L"Stäng",
        L"Avbryt",
        L"Filändelser:",
        L"Alla",
        L"Utan änd.",
        L"Namn (V)", L"Storlek (V)", L"Datum (V)", L"Åtgärd", L"Datum (H)", L"Storlek (H)", L"Namn (H)",
        L"Ignorera",
        L"Redo - Skriv (Tab kompletterar), släpp eller välj två mappar och tryck Jämför (F5)",
        L"Skannar mappar parallellt...",
        L"Synkroniserar (4 parallella trådar)...",
        L"Avbryter synkronisering...",
        L"Redo - %zu filer jämförda på %llu ms (Lika: %zu, Olika: %zu, Endast V: %zu, Endast H: %zu) | Synliga: %zu | %zu valda",
        L"Synkroniserar: %d / %d filer klara...",
        L"Ange både vänster och höger mappsökväg innan jämförelse.",
        L"De två valda mapparna är identiska. Välj två olika mappar.",
        L"Inga synliga filer med aktiv åtgärd (->, <-, X) att synkronisera.",
        L"Bekräfta synkronisering",
        L"Synkronisera de %zu synliga och filtrerade filerna?\n\n  -> Kopiera Vänster -> Höger: %zu\n  <- Kopiera Höger -> Vänster: %zu\n  X  Ta bort till Höger (Spegla): %zu",
        L"TwinDisk - Skanningsfel",
        L"Okänt fel vid skanning.",
        L"TwinDisk - Synkroniseringsvarningar",
        L"Synkronisering slutförd med %zu fel:\n\n",
        L"Synkronisering pågår. Avbryta och stänga?",
        L"Mappen hittades inte eller är otillgänglig: ",
        L"Skanningsfel (%lu): %s",
        L"Uppräkningsfel (%lu): %s",
        L"Åtgärden avbröts: ",
        L"Kopieringsfel (%lu): %s",
        L"Borttagningsfel (%lu): %s",
        L"Välj mapp",
        L"Gå",
        L"Upp (..)",
        L"Namn / Enhet",
        L"Typ",
        L"Överordnad mapp",
        L"Lokal disk",
        L"Nätverksenhet (SMB)",
        L"Flyttbar enhet",
        L"Optisk enhet",
        L"RAM-disk",
        L"Enhet",
        L"Mapp",
        L"Vald mapp: ",
        L"(välj en enhet)",
        L"Välj mapp",
        L"Avbryt",
        L"Välj en giltig mapp."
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

bool DirectoryExistsWin32(const std::wstring& path) {
    if (path.empty()) return false;
    const DWORD attrs = GetFileAttributesW(path.c_str());
    return (attrs != INVALID_FILE_ATTRIBUTES) && ((attrs & FILE_ATTRIBUTE_DIRECTORY) != 0);
}

std::wstring ExtractExtensionLower(const std::wstring& filename) {
    const size_t dot = filename.rfind(L'.');
    if (dot == std::wstring::npos || dot == 0 || dot == filename.size() - 1) {
        return L"";
    }
    std::wstring ext = filename.substr(dot);
    for (wchar_t& ch : ext) {
        ch = static_cast<wchar_t>(std::towlower(ch));
    }
    return ext;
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

// -----------------------------------------------------------------------------
// Data Structures for Scanning, Comparing & Syncing
// -----------------------------------------------------------------------------
struct FileEntry {
    std::wstring name;
    std::wstring ext;
    uint64_t     size = 0;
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
    bool                      success = false;
    std::wstring              errorMessage;
};

struct ExtButton {
    HWND         hwnd = nullptr;
    int          id = 0;
    std::wstring extKey;
    std::wstring label;
    int          width = 60;
};

struct SyncTask {
    SyncAction   action = SyncAction::Ignore;
    std::wstring srcPath;
    std::wstring dstPath;
    uint64_t     size = 0;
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
    int       dpi = 96;
    Lang      lang = Lang::EN;
    bool      darkMode = false;

    // Row 1 Controls
    HWND hEditLeft = nullptr;
    HWND hBtnBrowseLeft = nullptr;
    HWND hBtnSwap = nullptr;
    HWND hEditRight = nullptr;
    HWND hBtnBrowseRight = nullptr;
    HWND hCmbLang = nullptr;

    // Row 2 Controls
    HWND hBtnCompare = nullptr;
    HWND hChkAsymmetric = nullptr;
    HWND hGrpShow = nullptr;
    HWND hBtnShowL2R = nullptr;
    HWND hBtnShowEq = nullptr;
    HWND hBtnShowDiff = nullptr;
    HWND hBtnShowR2L = nullptr;
    HWND hBtnShowDups = nullptr;
    HWND hBtnShowSingles = nullptr;
    HWND hBtnSync = nullptr;
    HWND hBtnClose = nullptr;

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
    std::vector<CompareItem> allItems;
    std::vector<size_t>      filteredIndices;
    uint64_t                 lastScanMs = 0;

    // Sorting
    int  sortCol = 0;
    bool sortAsc = true;

    // Background operations
    std::atomic<bool> isScanning{false};
    std::atomic<bool> isSyncing{false};
    std::atomic<bool> cancelSync{false};
    std::thread       workerThread;
    std::mutex        syncSummaryMutex;
    SyncSummary       lastSyncSummary;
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

Lang DetectInitialLanguage() {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, REG_SUBKEY, 0, KEY_READ, &hKey) == ERROR_SUCCESS) {
        wchar_t buf[16]{};
        DWORD bytes = sizeof(buf);
        DWORD type = 0;
        if (RegQueryValueExW(hKey, REG_VAL_LANG, nullptr, &type, reinterpret_cast<LPBYTE>(buf), &bytes) == ERROR_SUCCESS &&
            type == REG_SZ)
        {
            for (size_t i = 0; i < static_cast<size_t>(Lang::COUNT); ++i) {
                if (wcscmp(buf, kLangTable[i].code) == 0) {
                    RegCloseKey(hKey);
                    return static_cast<Lang>(i);
                }
            }
        }
        RegCloseKey(hKey);
    }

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

void SaveLanguagePreference(Lang lang) {
    HKEY hKey = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, REG_SUBKEY, 0, nullptr, 0, KEY_WRITE, nullptr, &hKey, nullptr) == ERROR_SUCCESS) {
        const wchar_t* code = kLangTable[static_cast<size_t>(lang)].code;
        const DWORD bytes = static_cast<DWORD>((wcslen(code) + 1) * sizeof(wchar_t));
        RegSetValueExW(hKey, REG_VAL_LANG, 0, REG_SZ, reinterpret_cast<const BYTE*>(code), bytes);
        RegCloseKey(hKey);
    }
}

// -----------------------------------------------------------------------------
// Windows 10/11 Dark Mode Engine
// -----------------------------------------------------------------------------
constexpr COLORREF DARK_BG_COLOR       = RGB(28, 28, 28);
constexpr COLORREF DARK_ROW_ALT_COLOR  = RGB(35, 35, 35);
constexpr COLORREF DARK_EDIT_COLOR     = RGB(42, 42, 42);
constexpr COLORREF DARK_HEADER_COLOR   = RGB(40, 40, 40);
constexpr COLORREF DARK_BORDER_COLOR   = RGB(74, 74, 74);
constexpr COLORREF DARK_FOCUS_BORDER   = RGB(96, 165, 250);
constexpr COLORREF DARK_TEXT_COLOR     = RGB(240, 240, 240);
constexpr COLORREF DARK_SEL_COLOR      = RGB(52, 84, 134);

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
    // Ordinal 135: SetPreferredAppMode(AllowDark = 1) on Win10 1903+/Win11 (or AllowDarkModeForApp(TRUE) on 1809)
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

void SetControlFlatBorder(HWND hwnd, bool flatDark) {
    if (!hwnd) return;
    LONG_PTR exStyle = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
    if (flatDark) {
        exStyle &= ~WS_EX_CLIENTEDGE;
        style |= WS_BORDER;
    } else {
        exStyle |= WS_EX_CLIENTEDGE;
        style &= ~WS_BORDER;
    }
    SetWindowLongPtrW(hwnd, GWL_EXSTYLE, exStyle);
    SetWindowLongPtrW(hwnd, GWL_STYLE, style);
    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
}

void PaintDarkControlBorder(HWND hwnd) {
    if (!g_app.darkMode) return;
    HDC hdc = GetWindowDC(hwnd);
    if (!hdc) return;
    RECT rc{};
    GetWindowRect(hwnd, &rc);
    OffsetRect(&rc, -rc.left, -rc.top);
    const COLORREF borderCol = (GetFocus() == hwnd) ? DARK_FOCUS_BORDER : DARK_BORDER_COLOR;
    HBRUSH br = CreateSolidBrush(borderCol);
    FrameRect(hdc, &rc, br);
    DeleteObject(br);
    ReleaseDC(hwnd, hdc);
}

void ApplyListViewTheme(HWND hLv, bool dark) {
    if (!hLv) return;
    SetControlFlatBorder(hLv, dark);
    ListView_SetExtendedListViewStyleEx(hLv, LVS_EX_GRIDLINES, dark ? 0 : LVS_EX_GRIDLINES);

    if (dark) {
        ApplyUxTheme(hLv, L"DarkMode_Explorer", nullptr);
        ApplyUxTheme(ListView_GetHeader(hLv), L"DarkMode_ItemsView", nullptr);
        ListView_SetBkColor(hLv, DARK_BG_COLOR);
        ListView_SetTextBkColor(hLv, DARK_BG_COLOR);
        ListView_SetTextColor(hLv, DARK_TEXT_COLOR);
    } else {
        ApplyUxTheme(hLv, L"Explorer", nullptr);
        ApplyUxTheme(ListView_GetHeader(hLv), nullptr, nullptr);
        ListView_SetBkColor(hLv, GetSysColor(COLOR_WINDOW));
        ListView_SetTextBkColor(hLv, GetSysColor(COLOR_WINDOW));
        ListView_SetTextColor(hLv, GetSysColor(COLOR_WINDOWTEXT));
    }
    InvalidateRect(hLv, nullptr, TRUE);
}

LRESULT HandleDarkHeaderCustomDraw(HWND hHeader, NMLVCUSTOMDRAW* cd) {
    if (!g_app.darkMode) return CDRF_DODEFAULT;
    switch (cd->nmcd.dwDrawStage) {
    case CDDS_PREPAINT:
        return CDRF_NOTIFYITEMDRAW;
    case CDDS_ITEMPREPAINT: {
        RECT rc = cd->nmcd.rc;
        HBRUSH bg = CreateSolidBrush(DARK_HEADER_COLOR);
        FillRect(cd->nmcd.hdc, &rc, bg);
        DeleteObject(bg);

        HPEN sepPen = CreatePen(PS_SOLID, 1, DARK_BORDER_COLOR);
        HGDIOBJ oldPen = SelectObject(cd->nmcd.hdc, sepPen);
        MoveToEx(cd->nmcd.hdc, rc.right - 1, rc.top + 2, nullptr);
        LineTo(cd->nmcd.hdc, rc.right - 1, rc.bottom - 2);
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

        SetBkMode(cd->nmcd.hdc, TRANSPARENT);
        SetTextColor(cd->nmcd.hdc, DARK_TEXT_COLOR);
        HGDIOBJ oldFont = SelectObject(cd->nmcd.hdc, g_app.hFont);

        UINT dtFmt = DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX;
        if ((hdi.fmt & HDF_RIGHT) != 0) dtFmt |= DT_RIGHT;
        else if ((hdi.fmt & HDF_CENTER) != 0) dtFmt |= DT_CENTER;
        else dtFmt |= DT_LEFT;

        InflateRect(&rc, -ScaleDpi(6), 0);
        DrawTextW(cd->nmcd.hdc, textBuf, -1, &rc, dtFmt);
        SelectObject(cd->nmcd.hdc, oldFont);
        return CDRF_SKIPDEFAULT;
    }
    }
    return CDRF_DODEFAULT;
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

void AcceptAutoCompleteItem(int idx) {
    if (!g_app.hAcTargetEdit || idx < 0 || static_cast<size_t>(idx) >= g_app.acItems.size()) return;
    HWND target = g_app.hAcTargetEdit;
    const std::wstring chosen = g_app.acItems[static_cast<size_t>(idx)];
    g_app.acSuppressChange = true;
    SetWindowTextW(target, chosen.c_str());
    const int endPos = static_cast<int>(chosen.size());
    SendMessageW(target, EM_SETSEL, static_cast<WPARAM>(endPos), static_cast<LPARAM>(endPos));
    g_app.acSuppressChange = false;
    HideAutoCompletePopup();
    SetFocus(target);
}

void ShowAutoCompleteResults(HWND targetEdit, std::vector<std::wstring> items) {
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

    RECT rcEdit{};
    GetWindowRect(targetEdit, &rcEdit);
    const int itemH = static_cast<int>(SendMessageW(g_app.hAcPopup, LB_GETITEMHEIGHT, 0, 0));
    const int visibleRows = std::min<int>(static_cast<int>(g_app.acItems.size()), 8);
    const int popupW = std::max(ScaleDpi(260), static_cast<int>(rcEdit.right - rcEdit.left));
    const int popupH = visibleRows * std::max(itemH, ScaleDpi(18)) + ScaleDpi(4);

    SetWindowPos(g_app.hAcPopup, HWND_TOPMOST,
                 rcEdit.left, rcEdit.bottom + 1, popupW, popupH,
                 SWP_NOACTIVATE | SWP_SHOWWINDOW);
    InvalidateRect(g_app.hAcPopup, nullptr, TRUE);
}

void TriggerAsyncAutoComplete(HWND editHwnd) {
    const std::wstring text = GetWindowTextStr(editHwnd);
    const uint64_t gen = g_app.acGen.fetch_add(1, std::memory_order_relaxed) + 1;
    HWND notifyWnd = g_app.hMain;
    std::thread([notifyWnd, editHwnd, text, gen]() {
        auto res = std::make_unique<AutoCompleteResult>();
        res->targetEdit = editHwnd;
        res->generation = gen;
        res->suggestions = QueryDirectorySuggestions(text);
        if (IsWindow(notifyWnd)) {
            PostMessageW(notifyWnd, WM_APP_AC_RESULTS, 0, reinterpret_cast<LPARAM>(res.release()));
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
// Fast Single-Folder Non-Recursive Win32 Scanner (No std::filesystem, No Icons)
// -----------------------------------------------------------------------------
bool ScanDirectoryNonRecursive(const std::wstring& dir, const LangStrings& tr, std::vector<FileEntry>& outFiles, std::wstring& outError) {
    outFiles.clear();
    if (!DirectoryExistsWin32(dir)) {
        outError = tr.errFolderNotFound + dir;
        return false;
    }

    const std::wstring mask = MakeSearchMask(dir);
    WIN32_FIND_DATAW fd{};

    HANDLE hFind = FindFirstFileExW(
        mask.c_str(),
        FindExInfoBasic,
        &fd,
        FindExSearchNameMatch,
        nullptr,
        FIND_FIRST_EX_LARGE_FETCH);

    if (hFind == INVALID_HANDLE_VALUE) {
        const DWORD err = GetLastError();
        if (err == ERROR_INVALID_PARAMETER || err == ERROR_NOT_SUPPORTED) {
            hFind = FindFirstFileExW(
                mask.c_str(),
                FindExInfoBasic,
                &fd,
                FindExSearchNameMatch,
                nullptr,
                0);
        }
    }

    if (hFind == INVALID_HANDLE_VALUE) {
        const DWORD err = GetLastError();
        if (err == ERROR_FILE_NOT_FOUND || err == ERROR_NO_MORE_FILES) {
            return true;
        }
        wchar_t msgBuf[512]{};
        _snwprintf_s(msgBuf, _countof(msgBuf), _TRUNCATE, tr.errScanCodeFmt, err, dir.c_str());
        outError = msgBuf;
        return false;
    }

    ScopedFindHandle findGuard(hFind);
    outFiles.reserve(256);

    do {
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
            continue;
        }
        FileEntry entry;
        entry.name = fd.cFileName;
        entry.ext = ExtractExtensionLower(entry.name);
        entry.size = (static_cast<uint64_t>(fd.nFileSizeHigh) << 32) | static_cast<uint64_t>(fd.nFileSizeLow);
        entry.ftCreate = fd.ftCreationTime;
        entry.ftAccess = fd.ftLastAccessTime;
        entry.ftWrite = fd.ftLastWriteTime;
        outFiles.push_back(std::move(entry));
    } while (FindNextFileW(hFind, &fd));

    const DWORD lastErr = GetLastError();
    if (lastErr != ERROR_NO_MORE_FILES) {
        wchar_t msgBuf[512]{};
        _snwprintf_s(msgBuf, _countof(msgBuf), _TRUNCATE, tr.errEnumCodeFmt, lastErr, dir.c_str());
        outError = msgBuf;
        return false;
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
    std::wstring leftErr, rightErr;
    bool leftOk = false, rightOk = false;

    std::thread tLeft([&]() {
        leftOk = ScanDirectoryNonRecursive(leftDir, tr, leftFiles, leftErr);
    });
    std::thread tRight([&]() {
        rightOk = ScanDirectoryNonRecursive(rightDir, tr, rightFiles, rightErr);
    });
    tLeft.join();
    tRight.join();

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
    std::wstring typeLabel;
    bool         isParent = false;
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

std::vector<std::wstring> EnumerateSubdirectoriesSorted(const std::wstring& dir) {
    std::vector<std::wstring> dirs;
    const std::wstring mask = MakeSearchMask(dir);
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
    if (hFind == INVALID_HANDLE_VALUE) return dirs;

    ScopedFindHandle guard(hFind);
    do {
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0) continue;
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
        dirs.emplace_back(fd.cFileName);
    } while (FindNextFileW(hFind, &fd));

    std::sort(dirs.begin(), dirs.end(), [](const std::wstring& a, const std::wstring& b) {
        return CompareOrdinalCI(a, b) < 0;
    });
    return dirs;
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

    const auto subdirs = EnumerateSubdirectoriesSorted(data->fullPath);
    for (const auto& name : subdirs) {
        AddTreeFolderItem(st, hItem, name, JoinPath(data->fullPath, name), true);
    }

    TVITEMW upd{};
    upd.mask = TVIF_CHILDREN;
    upd.hItem = hItem;
    upd.cChildren = subdirs.empty() ? 0 : 1;
    TreeView_SetItem(st.hTree, &upd);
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

void PickerPopulate(FolderPickerState& st, const std::wstring& path) {
    const LangStrings& tr = Tr();
    st.entries.clear();
    ListView_DeleteAllItems(st.hList);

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

        PickerItem up;
        up.name = L"[ .. ]";
        up.typeLabel = tr.pkParentLabel;
        up.isParent = true;
        st.entries.push_back(std::move(up));

        const auto dirs = EnumerateSubdirectoriesSorted(st.currentDir);
        for (const auto& name : dirs) {
            PickerItem d;
            d.name = name;
            d.fullPath = JoinPath(st.currentDir, name);
            d.typeLabel = tr.pkFolderType;
            st.entries.push_back(std::move(d));
        }
    }

    for (size_t i = 0; i < st.entries.size(); ++i) {
        LVITEMW lvi{};
        lvi.mask = LVIF_TEXT;
        lvi.iItem = static_cast<int>(i);
        lvi.iSubItem = 0;
        lvi.pszText = const_cast<LPWSTR>(st.entries[i].name.c_str());
        ListView_InsertItem(st.hList, &lvi);
        ListView_SetItemText(st.hList, static_cast<int>(i), 1, const_cast<LPWSTR>(st.entries[i].typeLabel.c_str()));
    }

    if (!st.entries.empty()) {
        ListView_SetItemState(st.hList, 0, LVIS_FOCUSED, LVIS_FOCUSED);
    }
    PickerUpdateSelectionLabel(st);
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
    const int gap = ScaleDpi(8);
    const int rowH = ScaleDpi(26);
    const int btnGoW = ScaleDpi(64);
    const int btnUpW = ScaleDpi(82);
    const int btnActionW = ScaleDpi(140);

    const int editW = std::max(ScaleDpi(120), w - pad * 4 - btnGoW - btnUpW);
    MoveWindow(st.hEditPath, pad, pad, editW, rowH, TRUE);
    MoveWindow(st.hBtnGo, pad * 2 + editW, pad, btnGoW, rowH, TRUE);
    MoveWindow(st.hBtnUp, pad * 3 + editW + btnGoW, pad, btnUpW, rowH, TRUE);

    const int bodyTop = pad * 2 + rowH;
    const int bottomAreaH = rowH + pad * 2;
    const int bodyH = std::max(ScaleDpi(140), h - bodyTop - bottomAreaH - ScaleDpi(22) - pad);
    const int bodyW = std::max(ScaleDpi(240), w - pad * 2);

    const int treeW = std::max(ScaleDpi(180), (bodyW * 38) / 100);
    const int listX = pad + treeW + gap;
    const int listW = std::max(ScaleDpi(180), bodyW - treeW - gap);

    MoveWindow(st.hTree, pad, bodyTop, treeW, bodyH, TRUE);
    MoveWindow(st.hList, listX, bodyTop, listW, bodyH, TRUE);

    const int col1W = ScaleDpi(145);
    const int col0W = std::max(ScaleDpi(120), listW - col1W - ScaleDpi(22));
    ListView_SetColumnWidth(st.hList, 0, col0W);
    ListView_SetColumnWidth(st.hList, 1, col1W);

    const int selLblTop = bodyTop + bodyH + ScaleDpi(6);
    MoveWindow(st.hLblSelected, pad, selLblTop, bodyW, ScaleDpi(20), TRUE);

    const int btnTop = h - pad - rowH;
    MoveWindow(st.hBtnCancel, w - pad - ScaleDpi(96), btnTop, ScaleDpi(96), rowH, TRUE);
    MoveWindow(st.hBtnOk, w - pad * 2 - ScaleDpi(96) - btnActionW, btnTop, btnActionW, rowH, TRUE);
}

bool HandleEditAutoCompleteKeys(HWND hwnd, UINT uMsg, WPARAM wParam) {
    if (uMsg == WM_KEYDOWN) {
        if (wParam == VK_TAB) {
            if (g_app.hAcPopup && IsWindowVisible(g_app.hAcPopup) && !g_app.acItems.empty()) {
                int sel = static_cast<int>(SendMessageW(g_app.hAcPopup, LB_GETCURSEL, 0, 0));
                if (sel == LB_ERR) sel = 0;
                AcceptAutoCompleteItem(sel);
            } else {
                auto items = QueryDirectorySuggestions(GetWindowTextStr(hwnd));
                if (items.size() == 1) {
                    g_app.hAcTargetEdit = hwnd;
                    g_app.acItems = std::move(items);
                    AcceptAutoCompleteItem(0);
                } else if (!items.empty()) {
                    ShowAutoCompleteResults(hwnd, std::move(items));
                    SendMessageW(g_app.hAcPopup, LB_SETCURSEL, 0, 0);
                }
            }
            return true;
        }
        if (wParam == VK_DOWN) {
            if (g_app.hAcPopup && IsWindowVisible(g_app.hAcPopup) && !g_app.acItems.empty()) {
                int sel = static_cast<int>(SendMessageW(g_app.hAcPopup, LB_GETCURSEL, 0, 0));
                sel = (sel == LB_ERR) ? 0 : std::min<int>(sel + 1, static_cast<int>(g_app.acItems.size()) - 1);
                SendMessageW(g_app.hAcPopup, LB_SETCURSEL, static_cast<WPARAM>(sel), 0);
                return true;
            }
            auto items = QueryDirectorySuggestions(GetWindowTextStr(hwnd));
            if (!items.empty()) {
                ShowAutoCompleteResults(hwnd, std::move(items));
                SendMessageW(g_app.hAcPopup, LB_SETCURSEL, 0, 0);
                return true;
            }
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
                if (msg->wParam == VK_TAB && (GetKeyState(VK_SHIFT) & 0x8000) == 0 &&
                    (GetWindowTextLengthW(hwnd) > 0 || (g_app.hAcPopup && IsWindowVisible(g_app.hAcPopup))))
                {
                    return code | DLGC_WANTTAB;
                }
            }
        }
        return code;
    }
    if (uMsg == WM_NCPAINT) {
        const LRESULT r = DefSubclassProc(hwnd, uMsg, wParam, lParam);
        PaintDarkControlBorder(hwnd);
        return r;
    }
    if (uMsg == WM_SETFOCUS || uMsg == WM_KILLFOCUS) {
        if (uMsg == WM_KILLFOCUS) {
            POINT pt{};
            GetCursorPos(&pt);
            if (!g_app.hAcPopup || WindowFromPoint(pt) != g_app.hAcPopup) {
                HideAutoCompletePopup();
            }
        }
        InvalidateRect(hwnd, nullptr, TRUE);
        RedrawWindow(hwnd, nullptr, nullptr, RDW_FRAME | RDW_INVALIDATE);
    }
    if (HandleEditAutoCompleteKeys(hwnd, uMsg, wParam)) {
        return 0;
    }
    if (uMsg == WM_CHAR && wParam == VK_TAB) {
        return 0; // Suppress system bell on Tab completion
    }
    if (uMsg == WM_TIMER && wParam == TIMER_AUTOCOMPLETE) {
        KillTimer(hwnd, TIMER_AUTOCOMPLETE);
        TriggerAsyncAutoComplete(hwnd);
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
        auto* st = reinterpret_cast<FolderPickerState*>(dwRefData);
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
        SetTextColor(hdc, GetSysColor(COLOR_WINDOWTEXT));
        return reinterpret_cast<LRESULT>(GetSysColorBrush(COLOR_3DFACE));
    }
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORLISTBOX: {
        if (g_app.darkMode) {
            HDC hdc = reinterpret_cast<HDC>(wParam);
            SetBkColor(hdc, DARK_EDIT_COLOR);
            SetTextColor(hdc, DARK_TEXT_COLOR);
            return reinterpret_cast<LRESULT>(g_app.hBrushDarkEdit);
        }
        break;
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
                        PickerPopulate(*st, data->fullPath);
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
                if (nm->code == NM_CUSTOMDRAW && g_app.darkMode) {
                    auto* cd = reinterpret_cast<NMLVCUSTOMDRAW*>(lParam);
                    if (cd->nmcd.dwDrawStage == CDDS_PREPAINT) {
                        return CDRF_NOTIFYITEMDRAW;
                    }
                    if (cd->nmcd.dwDrawStage == CDDS_ITEMPREPAINT) {
                        const bool sel = (cd->nmcd.uItemState & CDIS_SELECTED) != 0;
                        const size_t row = static_cast<size_t>(cd->nmcd.dwItemSpec);
                        cd->clrTextBk = sel ? DARK_SEL_COLOR : (((row % 2) == 0) ? DARK_BG_COLOR : DARK_ROW_ALT_COLOR);
                        cd->clrText = DARK_TEXT_COLOR;
                        return CDRF_NEWFONT;
                    }
                }
            } else if (nm->hwndFrom == ListView_GetHeader(st->hList) && nm->code == NM_CUSTOMDRAW) {
                return HandleDarkHeaderCustomDraw(nm->hwndFrom, reinterpret_cast<NMLVCUSTOMDRAW*>(lParam));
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

    const int dlgW = ScaleDpi(760);
    const int dlgH = ScaleDpi(510);
    RECT ownerRc{};
    GetWindowRect(hOwner, &ownerRc);
    const int x = ownerRc.left + (ownerRc.right - ownerRc.left - dlgW) / 2;
    const int y = ownerRc.top + (ownerRc.bottom - ownerRc.top - dlgH) / 2;

    st.hDlg = CreateWindowExW(
        WS_EX_DLGMODALFRAME,
        PICKER_WND_CLASS,
        tr.pkTitle,
        WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | WS_VISIBLE,
        x, y, dlgW, dlgH,
        hOwner, nullptr, g_app.hInst, &st);

    if (!st.hDlg) return false;

    st.hEditPath = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
        0, 0, 100, 24, st.hDlg, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_PK_EDIT_PATH)), g_app.hInst, nullptr);
    st.hBtnGo = CreateWindowExW(0, L"BUTTON", tr.pkGo,
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
        0, 0, 50, 24, st.hDlg, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_PK_BTN_GO)), g_app.hInst, nullptr);
    st.hBtnUp = CreateWindowExW(0, L"BUTTON", tr.pkUp,
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
        0, 0, 70, 24, st.hDlg, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_PK_BTN_UP)), g_app.hInst, nullptr);

    st.hTree = CreateWindowExW(WS_EX_CLIENTEDGE, WC_TREEVIEWW, L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | TVS_HASBUTTONS | TVS_HASLINES | TVS_LINESATROOT | TVS_SHOWSELALWAYS,
        0, 0, 220, 260, st.hDlg, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_PK_TREE)), g_app.hInst, nullptr);

    st.hList = CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS,
        0, 0, 320, 260, st.hDlg, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_PK_LIST)), g_app.hInst, nullptr);
    ListView_SetExtendedListViewStyle(st.hList, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);

    LVCOLUMNW col{};
    col.mask = LVCF_TEXT | LVCF_WIDTH;
    col.pszText = const_cast<LPWSTR>(tr.pkColName);
    col.cx = ScaleDpi(260);
    ListView_InsertColumn(st.hList, 0, &col);
    col.pszText = const_cast<LPWSTR>(tr.pkColType);
    col.cx = ScaleDpi(145);
    ListView_InsertColumn(st.hList, 1, &col);

    st.hLblSelected = CreateWindowExW(0, L"STATIC", tr.pkSelectedPrefix,
        WS_CHILD | WS_VISIBLE | SS_ENDELLIPSIS,
        0, 0, 200, 20, st.hDlg, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_PK_LBL_SELECTED)), g_app.hInst, nullptr);

    st.hBtnOk = CreateWindowExW(0, L"BUTTON", tr.pkBtnSelect,
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
        0, 0, 130, 26, st.hDlg, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_PK_BTN_OK)), g_app.hInst, nullptr);
    st.hBtnCancel = CreateWindowExW(0, L"BUTTON", tr.pkBtnCancel,
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
        0, 0, 96, 26, st.hDlg, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_PK_BTN_CANCEL)), g_app.hInst, nullptr);

    for (HWND hCtrl : { st.hEditPath, st.hBtnGo, st.hBtnUp, st.hTree, st.hList, st.hLblSelected, st.hBtnOk, st.hBtnCancel }) {
        SendMessageW(hCtrl, WM_SETFONT, reinterpret_cast<WPARAM>(g_app.hFont), TRUE);
    }

    if (g_app.darkMode) {
        SetClassLongPtrW(st.hDlg, GCLP_HBRBACKGROUND, reinterpret_cast<LONG_PTR>(g_app.hBrushDarkBg));
        ApplyDwmDarkTitleBar(st.hDlg, true);
        SetControlFlatBorder(st.hEditPath, true);
        SetControlFlatBorder(st.hTree, true);
        ApplyUxTheme(st.hBtnGo, L"DarkMode_Explorer", nullptr);
        ApplyUxTheme(st.hBtnUp, L"DarkMode_Explorer", nullptr);
        ApplyUxTheme(st.hBtnOk, L"DarkMode_Explorer", nullptr);
        ApplyUxTheme(st.hBtnCancel, L"DarkMode_Explorer", nullptr);
        ApplyUxTheme(st.hTree, L"DarkMode_Explorer", nullptr);
        TreeView_SetBkColor(st.hTree, DARK_BG_COLOR);
        TreeView_SetTextColor(st.hTree, DARK_TEXT_COLOR);
        TreeView_SetLineColor(st.hTree, DARK_BORDER_COLOR);
        ApplyListViewTheme(st.hList, true);
    }

    SetWindowSubclass(st.hEditPath, PickerEditSubclassProc, 1, reinterpret_cast<DWORD_PTR>(&st));
    SetWindowSubclass(st.hList, PickerListSubclassProc, 1, reinterpret_cast<DWORD_PTR>(&st));

    RECT rc{};
    GetClientRect(st.hDlg, &rc);
    PickerLayout(st, rc.right - rc.left, rc.bottom - rc.top);

    PopulateTreeDrives(st);
    const std::wstring startDir = TrimPath(initialDir);
    PickerPopulate(st, DirectoryExistsWin32(startDir) ? startDir : L"");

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
bool IsChecked(HWND hBtn) {
    return SendMessageW(hBtn, BM_GETCHECK, 0, 0) == BST_CHECKED;
}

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

    wchar_t buf[512]{};
    if (g_app.allItems.empty() && g_app.lastScanMs == 0) {
        _snwprintf_s(buf, _countof(buf), _TRUNCATE, L"%s", tr.statusReadyIdle);
    } else {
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
    }
    SetWindowTextW(g_app.hStatusLabel, buf);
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

void ApplyFilters() {
    const bool showL2R = IsChecked(g_app.hBtnShowL2R);
    const bool showEq = IsChecked(g_app.hBtnShowEq);
    const bool showDiff = IsChecked(g_app.hBtnShowDiff);
    const bool showR2L = IsChecked(g_app.hBtnShowR2L);
    const bool showDups = IsChecked(g_app.hBtnShowDups);
    const bool showSingles = IsChecked(g_app.hBtnShowSingles);
    const bool allExts = IsChecked(g_app.hBtnExtAll);

    std::set<std::wstring> activeExts;
    if (!allExts) {
        for (const auto& eb : g_app.extButtons) {
            if (IsChecked(eb.hwnd)) {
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
    InvalidateRect(g_app.hListView, nullptr, FALSE);
    UpdateStatusLabel();
}

void RecomputeAsymmetricActions() {
    const bool asymmetric = IsChecked(g_app.hChkAsymmetric);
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

int MeasureButtonWidth(const std::wstring& text, int minW) {
    HDC hdc = GetDC(g_app.hMain);
    HGDIOBJ oldFont = SelectObject(hdc, g_app.hFont);
    SIZE sz{};
    GetTextExtentPoint32W(hdc, text.c_str(), static_cast<int>(text.size()), &sz);
    SelectObject(hdc, oldFont);
    ReleaseDC(g_app.hMain, hdc);
    return std::max(minW, static_cast<int>(sz.cx) + ScaleDpi(20));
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

    const int row1Y = pad;
    const int row1H = ScaleDpi(25);
    const int browseW = ScaleDpi(34);
    const int swapW = ScaleDpi(34);
    const int langW = ScaleDpi(96);
    const int availPathW = std::max(ScaleDpi(180), w - pad * 2 - browseW * 2 - swapW - langW - gap * 5);
    const int editW = availPathW / 2;

    int x = pad;
    MoveWindow(g_app.hEditLeft, x, row1Y, editW, row1H, TRUE);
    x += editW + gap;
    MoveWindow(g_app.hBtnBrowseLeft, x, row1Y, browseW, row1H, TRUE);
    x += browseW + gap;
    MoveWindow(g_app.hBtnSwap, x, row1Y, swapW, row1H, TRUE);
    x += swapW + gap;
    MoveWindow(g_app.hEditRight, x, row1Y, editW, row1H, TRUE);
    x += editW + gap;
    MoveWindow(g_app.hBtnBrowseRight, x, row1Y, browseW, row1H, TRUE);
    x += browseW + gap;
    MoveWindow(g_app.hCmbLang, x, row1Y, w - pad - x, ScaleDpi(180), TRUE);

    const int row2Y = row1Y + row1H + ScaleDpi(8);
    const int row2H = ScaleDpi(78);

    const int leftColW = ScaleDpi(250);
    const int rightColW = ScaleDpi(130);

    MoveWindow(g_app.hBtnCompare, pad, row2Y + ScaleDpi(4), ScaleDpi(220), ScaleDpi(32), TRUE);
    MoveWindow(g_app.hChkAsymmetric, pad, row2Y + ScaleDpi(40), leftColW, ScaleDpi(36), TRUE);

    const int rightX = w - pad - rightColW;
    MoveWindow(g_app.hBtnSync, rightX, row2Y + ScaleDpi(4), rightColW, ScaleDpi(32), TRUE);
    MoveWindow(g_app.hBtnClose, rightX, row2Y + ScaleDpi(42), rightColW, ScaleDpi(30), TRUE);

    const int grpX = pad + leftColW + ScaleDpi(12);
    const int grpW = std::max(ScaleDpi(320), rightX - grpX - ScaleDpi(14));
    MoveWindow(g_app.hGrpShow, grpX, row2Y, grpW, row2H, TRUE);

    const int innerPad = ScaleDpi(10);
    const int btnTop = row2Y + ScaleDpi(20);
    const int btnH = ScaleDpi(44);
    const int dupW = std::clamp((grpW - innerPad * 2) / 4, ScaleDpi(80), ScaleDpi(114));
    const int statusAreaW = std::max(ScaleDpi(180), grpW - innerPad * 3 - dupW);
    const int sBtnW = std::max(ScaleDpi(44), (statusAreaW - gap * 3) / 4);

    int sx = grpX + innerPad;
    MoveWindow(g_app.hBtnShowL2R, sx, btnTop, sBtnW, btnH, TRUE); sx += sBtnW + gap;
    MoveWindow(g_app.hBtnShowEq, sx, btnTop, sBtnW, btnH, TRUE);  sx += sBtnW + gap;
    MoveWindow(g_app.hBtnShowDiff, sx, btnTop, sBtnW, btnH, TRUE); sx += sBtnW + gap;
    MoveWindow(g_app.hBtnShowR2L, sx, btnTop, sBtnW, btnH, TRUE);

    const int dupX = grpX + grpW - innerPad - dupW;
    const int halfH = ScaleDpi(21);
    MoveWindow(g_app.hBtnShowDups, dupX, btnTop, dupW, halfH, TRUE);
    MoveWindow(g_app.hBtnShowSingles, dupX, btnTop + halfH + ScaleDpi(2), dupW, halfH, TRUE);

    const int row3Y = row2Y + row2H + ScaleDpi(8);
    const int extBtnH = ScaleDpi(24);
    const int extGapX = ScaleDpi(5);
    const int extGapY = ScaleDpi(4);

    const int lblExtW = ScaleDpi(82);
    MoveWindow(g_app.hLblExt, pad, row3Y + ScaleDpi(3), lblExtW, ScaleDpi(20), TRUE);

    int curX = pad + lblExtW + extGapX;
    int curY = row3Y;
    const int maxX = w - pad;

    const int allBtnW = MeasureButtonWidth(Tr().btnExtAll, ScaleDpi(62));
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

    const int bottomH = ScaleDpi(24);
    const int bottomY = h - pad - bottomH;
    const int progW = ScaleDpi(210);
    MoveWindow(g_app.hProgress, w - pad - progW, bottomY + ScaleDpi(2), progW, bottomH - ScaleDpi(4), TRUE);
    MoveWindow(g_app.hStatusLabel, pad, bottomY, std::max(ScaleDpi(150), w - pad * 3 - progW), bottomH, TRUE);

    const int listY = extBarBottom + ScaleDpi(8);
    const int listH = std::max(ScaleDpi(100), bottomY - ScaleDpi(8) - listY);
    const int listW = std::max(ScaleDpi(200), w - pad * 2);
    MoveWindow(g_app.hListView, pad, listY, listW, listH, TRUE);

    const int actionW = ScaleDpi(68);
    const int dateW = ScaleDpi(130);
    const int sizeW = ScaleDpi(95);
    const int nameW = std::max(ScaleDpi(120), (listW - actionW - dateW * 2 - sizeW * 2 - ScaleDpi(22)) / 2);

    ListView_SetColumnWidth(g_app.hListView, 0, nameW);
    ListView_SetColumnWidth(g_app.hListView, 1, sizeW);
    ListView_SetColumnWidth(g_app.hListView, 2, dateW);
    ListView_SetColumnWidth(g_app.hListView, 3, actionW);
    ListView_SetColumnWidth(g_app.hListView, 4, dateW);
    ListView_SetColumnWidth(g_app.hListView, 5, sizeW);
    ListView_SetColumnWidth(g_app.hListView, 6, nameW);
}

void ApplyLanguageToUi() {
    const LangStrings& tr = Tr();

    const std::wstring title = std::wstring(L"TwinDisk v") + TWINDISK_VERSION_STR + L" - " + tr.appSubtitle;
    SetWindowTextW(g_app.hMain, title.c_str());

    SetWindowTextW(g_app.hBtnCompare, tr.btnCompare);
    SetWindowTextW(g_app.hChkAsymmetric, tr.chkAsymmetric);
    SetWindowTextW(g_app.hGrpShow, tr.grpShow);
    SetWindowTextW(g_app.hBtnShowL2R, tr.showL2R);
    SetWindowTextW(g_app.hBtnShowEq, tr.showEq);
    SetWindowTextW(g_app.hBtnShowDiff, tr.showDiff);
    SetWindowTextW(g_app.hBtnShowR2L, tr.showR2L);
    SetWindowTextW(g_app.hBtnShowDups, tr.showDups);
    SetWindowTextW(g_app.hBtnShowSingles, tr.showSingles);
    SetWindowTextW(g_app.hBtnSync, tr.btnSync);
    SetWindowTextW(g_app.hBtnClose, g_app.isSyncing.load() ? tr.btnCancel : tr.btnClose);
    SetWindowTextW(g_app.hLblExt, tr.lblExtensions);
    SetWindowTextW(g_app.hBtnExtAll, tr.btnExtAll);

    for (auto& eb : g_app.extButtons) {
        if (eb.extKey.empty()) {
            eb.label = tr.btnNoExt;
            eb.width = MeasureButtonWidth(eb.label, ScaleDpi(50));
            SetWindowTextW(eb.hwnd, eb.label.c_str());
        }
    }

    const wchar_t* colTitles[] = {
        tr.colNameLeft, tr.colSizeLeft, tr.colDateLeft,
        tr.colAction,
        tr.colDateRight, tr.colSizeRight, tr.colNameRight
    };
    for (int i = 0; i < 7; ++i) {
        LVCOLUMNW lvc{};
        lvc.mask = LVCF_TEXT;
        lvc.pszText = const_cast<LPWSTR>(colTitles[i]);
        ListView_SetColumn(g_app.hListView, i, &lvc);
    }

    LayoutControls();
    InvalidateRect(g_app.hListView, nullptr, FALSE);
    InvalidateRect(g_app.hMain, nullptr, TRUE);
    UpdateStatusLabel();
}

void RebuildExtensionBar(const std::vector<std::wstring>& uniqueExts) {
    for (const auto& eb : g_app.extButtons) {
        if (eb.hwnd) {
            DestroyWindow(eb.hwnd);
        }
    }
    g_app.extButtons.clear();

    SendMessageW(g_app.hBtnExtAll, BM_SETCHECK, BST_CHECKED, 0);
    const LangStrings& tr = Tr();

    for (size_t i = 0; i < uniqueExts.size(); ++i) {
        ExtButton eb;
        eb.extKey = uniqueExts[i];
        eb.label = eb.extKey.empty() ? tr.btnNoExt : eb.extKey;
        eb.id = IDC_EXT_BASE + static_cast<int>(i);
        eb.width = MeasureButtonWidth(eb.label, ScaleDpi(50));

        eb.hwnd = CreateWindowExW(
            0, L"BUTTON", eb.label.c_str(),
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX | BS_PUSHLIKE,
            0, 0, eb.width, ScaleDpi(24),
            g_app.hMain,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(eb.id)),
            g_app.hInst, nullptr);
        SendMessageW(eb.hwnd, WM_SETFONT, reinterpret_cast<WPARAM>(g_app.hFont), TRUE);
        ApplyUxTheme(eb.hwnd, g_app.darkMode ? L"DarkMode_Explorer" : nullptr, nullptr);
        g_app.extButtons.push_back(std::move(eb));
    }

    LayoutControls();
    InvalidateRect(g_app.hMain, nullptr, TRUE);
}

void CycleRowAction(int rowIdx) {
    if (rowIdx < 0 || static_cast<size_t>(rowIdx) >= g_app.filteredIndices.size()) return;
    CompareItem& item = g_app.allItems[g_app.filteredIndices[static_cast<size_t>(rowIdx)]];
    const bool asymmetric = IsChecked(g_app.hChkAsymmetric);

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

void SetUiBusy(bool busy, bool syncing) {
    const BOOL en = busy ? FALSE : TRUE;
    EnableWindow(g_app.hEditLeft, en);
    EnableWindow(g_app.hBtnBrowseLeft, en);
    EnableWindow(g_app.hBtnSwap, en);
    EnableWindow(g_app.hEditRight, en);
    EnableWindow(g_app.hBtnBrowseRight, en);
    EnableWindow(g_app.hCmbLang, en);
    EnableWindow(g_app.hBtnCompare, en);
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

    SetWindowTextW(g_app.hBtnClose, syncing ? Tr().btnCancel : Tr().btnClose);
    EnableWindow(g_app.hBtnClose, (busy && !syncing) ? FALSE : TRUE);
}

// -----------------------------------------------------------------------------
// Asynchronous Compare & 4-Thread VPN-Optimized Sync Engine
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
    const bool asymmetric = IsChecked(g_app.hChkAsymmetric);
    const Lang activeLang = g_app.lang;

    if (g_app.workerThread.joinable()) {
        g_app.workerThread.join();
    }

    g_app.isScanning.store(true);
    SetUiBusy(true, false);
    SetWindowTextW(g_app.hStatusLabel, tr.statusScanning);
    SendMessageW(g_app.hProgress, PBM_SETPOS, 0, 0);

    HWND hMain = g_app.hMain;
    g_app.workerThread = std::thread([hMain, leftDir, rightDir, asymmetric, activeLang]() {
        auto res = ExecuteParallelScanAndCompare(leftDir, rightDir, asymmetric, activeLang);
        PostMessageW(hMain, WM_APP_SCAN_DONE, 0, reinterpret_cast<LPARAM>(res.release()));
    });
}

DWORD CALLBACK CopyProgressProc(
    LARGE_INTEGER /*TotalFileSize*/,
    LARGE_INTEGER /*TotalBytesTransferred*/,
    LARGE_INTEGER /*StreamSize*/,
    LARGE_INTEGER /*StreamBytesTransferred*/,
    DWORD /*dwStreamNumber*/,
    DWORD /*dwCallbackReason*/,
    HANDLE /*hSourceFile*/,
    HANDLE /*hDestinationFile*/,
    LPVOID /*lpData*/)
{
    return g_app.cancelSync.load(std::memory_order_relaxed) ? PROGRESS_CANCEL : PROGRESS_CONTINUE;
}

bool ClearReadOnlyIfExists(const std::wstring& path) {
    const DWORD attrs = GetFileAttributesW(path.c_str());
    if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_READONLY) != 0) {
        return SetFileAttributesW(path.c_str(), attrs & ~FILE_ATTRIBUTE_READONLY) != FALSE;
    }
    return true;
}

bool CopyFileVpnOptimized(const SyncTask& task, const LangStrings& tr, std::wstring& outErr) {
    ClearReadOnlyIfExists(task.dstPath);

    BOOL cancelFlag = FALSE;
    const DWORD flags = (task.size > NO_BUFFERING_THRESHOLD) ? COPY_FILE_NO_BUFFERING : 0;

    BOOL copied = CopyFileExW(
        task.srcPath.c_str(),
        task.dstPath.c_str(),
        CopyProgressProc,
        nullptr,
        &cancelFlag,
        flags);

    if (!copied && flags != 0 && !g_app.cancelSync.load()) {
        copied = CopyFileExW(
            task.srcPath.c_str(),
            task.dstPath.c_str(),
            CopyProgressProc,
            nullptr,
            &cancelFlag,
            0);
    }

    if (!copied) {
        const DWORD err = GetLastError();
        if (err == ERROR_REQUEST_ABORTED || g_app.cancelSync.load()) {
            outErr = tr.errCopyAborted + task.dstPath;
        } else {
            wchar_t buf[512]{};
            _snwprintf_s(buf, _countof(buf), _TRUNCATE, tr.errCopyCodeFmt, err, task.dstPath.c_str());
            outErr = buf;
        }
        return false;
    }

    ClearReadOnlyIfExists(task.dstPath);
    ScopedHandle hDst(CreateFileW(
        task.dstPath.c_str(),
        FILE_WRITE_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL,
        nullptr));

    if (hDst.valid()) {
        SetFileTime(hDst.handle, &task.ftCreate, &task.ftAccess, &task.ftWrite);
    }
    return true;
}

bool DeleteFileWin32(const SyncTask& task, const LangStrings& tr, std::wstring& outErr) {
    ClearReadOnlyIfExists(task.dstPath);
    if (!DeleteFileW(task.dstPath.c_str())) {
        const DWORD err = GetLastError();
        wchar_t buf[512]{};
        _snwprintf_s(buf, _countof(buf), _TRUNCATE, tr.errDeleteCodeFmt, err, task.dstPath.c_str());
        outErr = buf;
        return false;
    }
    return true;
}

void StartSynchronize() {
    if (g_app.isScanning.load() || g_app.isSyncing.load()) return;
    HideAutoCompletePopup();

    const LangStrings& tr = Tr();
    std::vector<SyncTask> tasks;
    size_t countL2R = 0, countR2L = 0, countDel = 0;

    for (size_t idx : g_app.filteredIndices) {
        const CompareItem& item = g_app.allItems[idx];
        if (item.action == SyncAction::CopyL2R && item.hasLeft) {
            SyncTask t;
            t.action = SyncAction::CopyL2R;
            t.srcPath = JoinPath(g_app.currentLeftDir, item.leftName);
            t.dstPath = JoinPath(g_app.currentRightDir, item.leftName);
            t.size = item.leftSize;
            t.ftCreate = item.leftCreate;
            t.ftAccess = item.leftAccess;
            t.ftWrite = item.leftWrite;
            tasks.push_back(std::move(t));
            ++countL2R;
        } else if (item.action == SyncAction::CopyR2L && item.hasRight) {
            SyncTask t;
            t.action = SyncAction::CopyR2L;
            t.srcPath = JoinPath(g_app.currentRightDir, item.rightName);
            t.dstPath = JoinPath(g_app.currentLeftDir, item.rightName);
            t.size = item.rightSize;
            t.ftCreate = item.rightCreate;
            t.ftAccess = item.rightAccess;
            t.ftWrite = item.rightWrite;
            tasks.push_back(std::move(t));
            ++countR2L;
        } else if (item.action == SyncAction::DeleteRight && item.hasRight) {
            SyncTask t;
            t.action = SyncAction::DeleteRight;
            t.dstPath = JoinPath(g_app.currentRightDir, item.rightName);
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

    g_app.isSyncing.store(true);
    g_app.cancelSync.store(false);
    SetUiBusy(true, true);

    SendMessageW(g_app.hProgress, PBM_SETRANGE32, 0, static_cast<LPARAM>(tasks.size()));
    SendMessageW(g_app.hProgress, PBM_SETPOS, 0, 0);
    SetWindowTextW(g_app.hStatusLabel, tr.statusSyncingInit);

    {
        std::lock_guard<std::mutex> lk(g_app.syncSummaryMutex);
        g_app.lastSyncSummary = SyncSummary{};
    }

    HWND hMain = g_app.hMain;
    const Lang activeLang = g_app.lang;
    g_app.workerThread = std::thread([hMain, activeLang, tasks = std::move(tasks)]() mutable {
        const LangStrings& langStr = kLangTable[static_cast<size_t>(activeLang)];
        const size_t total = tasks.size();
        std::atomic<size_t> nextIdx{0};
        std::atomic<size_t> completed{0};
        std::atomic<size_t> okCount{0};
        std::atomic<size_t> errCount{0};
        std::mutex errMutex;
        std::vector<std::wstring> errors;

        const size_t numThreads = std::min(COPY_WORKER_THREADS, total);
        std::vector<std::thread> pool;
        pool.reserve(numThreads);

        for (size_t t = 0; t < numThreads; ++t) {
            pool.emplace_back([&]() {
                while (!g_app.cancelSync.load(std::memory_order_relaxed)) {
                    const size_t idx = nextIdx.fetch_add(1, std::memory_order_relaxed);
                    if (idx >= total) break;

                    const SyncTask& task = tasks[idx];
                    std::wstring errMsg;
                    bool ok = false;
                    if (task.action == SyncAction::DeleteRight) {
                        ok = DeleteFileWin32(task, langStr, errMsg);
                    } else {
                        ok = CopyFileVpnOptimized(task, langStr, errMsg);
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

                    const size_t doneNow = completed.fetch_add(1, std::memory_order_relaxed) + 1;
                    PostMessageW(hMain, WM_APP_SYNC_PROGRESS,
                                 static_cast<WPARAM>(doneNow),
                                 static_cast<LPARAM>(total));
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
// Custom Draw Helpers (Colored Arrows, ListView Dark Rows, Owner-Draw ComboBox)
// -----------------------------------------------------------------------------
void DrawColoredArrowGlyph(HDC hdc, const RECT& rc, int ctrlId) {
    const int cy = (rc.top + rc.bottom) / 2;
    const int x0 = rc.left + ScaleDpi(8);
    const int x1 = x0 + ScaleDpi(14);

    if (ctrlId == IDC_BTN_SHOW_L2R) {
        const COLORREF col = g_app.darkMode ? RGB(80, 210, 100) : RGB(0, 140, 0);
        HPEN pen = CreatePen(PS_SOLID, std::max(2, ScaleDpi(2)), col);
        HGDIOBJ oldPen = SelectObject(hdc, pen);
        MoveToEx(hdc, x0, cy, nullptr);
        LineTo(hdc, x1 - ScaleDpi(2), cy);
        MoveToEx(hdc, x1 - ScaleDpi(6), cy - ScaleDpi(4), nullptr);
        LineTo(hdc, x1 - ScaleDpi(1), cy);
        LineTo(hdc, x1 - ScaleDpi(6), cy + ScaleDpi(4));
        SelectObject(hdc, oldPen);
        DeleteObject(pen);
    } else if (ctrlId == IDC_BTN_SHOW_R2L) {
        const COLORREF col = g_app.darkMode ? RGB(90, 165, 255) : RGB(0, 85, 205);
        HPEN pen = CreatePen(PS_SOLID, std::max(2, ScaleDpi(2)), col);
        HGDIOBJ oldPen = SelectObject(hdc, pen);
        MoveToEx(hdc, x1, cy, nullptr);
        LineTo(hdc, x0 + ScaleDpi(2), cy);
        MoveToEx(hdc, x0 + ScaleDpi(6), cy - ScaleDpi(4), nullptr);
        LineTo(hdc, x0 + ScaleDpi(1), cy);
        LineTo(hdc, x0 + ScaleDpi(6), cy + ScaleDpi(4));
        SelectObject(hdc, oldPen);
        DeleteObject(pen);
    } else if (ctrlId == IDC_BTN_SHOW_EQ) {
        const COLORREF col = g_app.darkMode ? RGB(195, 195, 195) : RGB(60, 60, 60);
        HPEN pen = CreatePen(PS_SOLID, std::max(2, ScaleDpi(2)), col);
        HGDIOBJ oldPen = SelectObject(hdc, pen);
        MoveToEx(hdc, x0 + ScaleDpi(2), cy - ScaleDpi(3), nullptr);
        LineTo(hdc, x1 - ScaleDpi(2), cy - ScaleDpi(3));
        MoveToEx(hdc, x0 + ScaleDpi(2), cy + ScaleDpi(3), nullptr);
        LineTo(hdc, x1 - ScaleDpi(2), cy + ScaleDpi(3));
        SelectObject(hdc, oldPen);
        DeleteObject(pen);
    } else if (ctrlId == IDC_BTN_SHOW_DIFF) {
        const COLORREF col = g_app.darkMode ? RGB(255, 95, 95) : RGB(205, 0, 0);
        HPEN pen = CreatePen(PS_SOLID, std::max(2, ScaleDpi(2)), col);
        HGDIOBJ oldPen = SelectObject(hdc, pen);
        MoveToEx(hdc, x0 + ScaleDpi(2), cy - ScaleDpi(3), nullptr);
        LineTo(hdc, x1 - ScaleDpi(2), cy - ScaleDpi(3));
        MoveToEx(hdc, x0 + ScaleDpi(2), cy + ScaleDpi(3), nullptr);
        LineTo(hdc, x1 - ScaleDpi(2), cy + ScaleDpi(3));
        MoveToEx(hdc, x0 + ScaleDpi(4), cy + ScaleDpi(6), nullptr);
        LineTo(hdc, x1 - ScaleDpi(4), cy - ScaleDpi(6));
        SelectObject(hdc, oldPen);
        DeleteObject(pen);
    }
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
        const bool isSelected = (cd->nmcd.uItemState & CDIS_SELECTED) != 0;
        const bool dark = g_app.darkMode;

        if (isSelected) {
            if (dark) {
                cd->clrTextBk = DARK_SEL_COLOR;
                cd->clrText = DARK_TEXT_COLOR;
            }
            return CDRF_DODEFAULT;
        }

        if (dark) {
            cd->clrTextBk = ((row % 2) == 0) ? DARK_BG_COLOR : DARK_ROW_ALT_COLOR;
        }

        COLORREF textCol = dark ? DARK_TEXT_COLOR : GetSysColor(COLOR_WINDOWTEXT);
        switch (item.action) {
        case SyncAction::CopyL2R:     textCol = dark ? RGB(80, 210, 100)  : RGB(0, 128, 0);   break;
        case SyncAction::CopyR2L:     textCol = dark ? RGB(90, 165, 255)  : RGB(0, 80, 200);  break;
        case SyncAction::Conflict:    textCol = dark ? RGB(255, 95, 95)   : RGB(205, 0, 0);   break;
        case SyncAction::DeleteRight: textCol = dark ? RGB(255, 70, 70)   : RGB(150, 0, 0);   break;
        case SyncAction::Equal:       textCol = dark ? RGB(170, 170, 170) : RGB(95, 95, 95);  break;
        case SyncAction::Ignore:      textCol = dark ? RGB(125, 125, 125) : RGB(145, 145, 145); break;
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
                ? (dark ? RGB(125, 125, 125) : RGB(145, 145, 145))
                : (dark ? DARK_TEXT_COLOR : GetSysColor(COLOR_WINDOWTEXT));
        }
        return CDRF_DODEFAULT;
    }
    }
    return CDRF_DODEFAULT;
}

void DrawOwnerLangComboItem(const DRAWITEMSTRUCT* dis) {
    if (!dis || dis->itemID == static_cast<UINT>(-1)) return;
    const bool dark = g_app.darkMode;
    const bool selected = (dis->itemState & ODS_SELECTED) != 0;
    const bool isFace = (dis->itemState & ODS_COMBOBOXEDIT) != 0;

    COLORREF bgCol = dark ? DARK_EDIT_COLOR : GetSysColor(COLOR_WINDOW);
    COLORREF txtCol = dark ? DARK_TEXT_COLOR : GetSysColor(COLOR_WINDOWTEXT);
    if (selected && !isFace) {
        bgCol = dark ? DARK_SEL_COLOR : GetSysColor(COLOR_HIGHLIGHT);
        txtCol = dark ? DARK_TEXT_COLOR : GetSysColor(COLOR_HIGHLIGHTTEXT);
    }

    HBRUSH brBg = CreateSolidBrush(bgCol);
    FillRect(dis->hDC, &dis->rcItem, brBg);
    DeleteObject(brBg);

    if (isFace) {
        HBRUSH brBorder = CreateSolidBrush(dark ? DARK_BORDER_COLOR : GetSysColor(COLOR_3DSHADOW));
        FrameRect(dis->hDC, &dis->rcItem, brBorder);
        DeleteObject(brBorder);

        // Draw crisp dropdown chevron on right side
        const int cx = dis->rcItem.right - ScaleDpi(12);
        const int cy = (dis->rcItem.top + dis->rcItem.bottom) / 2;
        HPEN pen = CreatePen(PS_SOLID, std::max(1, ScaleDpi(1)), txtCol);
        HGDIOBJ oldPen = SelectObject(dis->hDC, pen);
        MoveToEx(dis->hDC, cx - ScaleDpi(4), cy - ScaleDpi(2), nullptr);
        LineTo(dis->hDC, cx, cy + ScaleDpi(2));
        LineTo(dis->hDC, cx + ScaleDpi(4), cy - ScaleDpi(2));
        SelectObject(dis->hDC, oldPen);
        DeleteObject(pen);
    }

    if (dis->itemID < static_cast<UINT>(Lang::COUNT)) {
        RECT textRc = dis->rcItem;
        textRc.left += ScaleDpi(8);
        textRc.right -= isFace ? ScaleDpi(20) : ScaleDpi(6);
        SetBkMode(dis->hDC, TRANSPARENT);
        SetTextColor(dis->hDC, txtCol);
        DrawTextW(dis->hDC, kLangTable[dis->itemID].nativeName, -1, &textRc,
                  DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX);
    }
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
                if (msg->wParam == VK_TAB && (GetKeyState(VK_SHIFT) & 0x8000) == 0 &&
                    (GetWindowTextLengthW(hwnd) > 0 || (g_app.hAcPopup && IsWindowVisible(g_app.hAcPopup))))
                {
                    return code | DLGC_WANTTAB;
                }
            }
        }
        return code;
    }
    if (uMsg == WM_NCPAINT) {
        const LRESULT r = DefSubclassProc(hwnd, uMsg, wParam, lParam);
        PaintDarkControlBorder(hwnd);
        return r;
    }
    if (uMsg == WM_SETFOCUS || uMsg == WM_KILLFOCUS) {
        if (uMsg == WM_KILLFOCUS) {
            POINT pt{};
            GetCursorPos(&pt);
            if (!g_app.hAcPopup || WindowFromPoint(pt) != g_app.hAcPopup) {
                HideAutoCompletePopup();
            }
        }
        InvalidateRect(hwnd, nullptr, TRUE);
        RedrawWindow(hwnd, nullptr, nullptr, RDW_FRAME | RDW_INVALIDATE);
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
        TriggerAsyncAutoComplete(hwnd);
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

    g_app.hEditLeft = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
        0, 0, 100, 24, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_EDIT_LEFT)), g_app.hInst, nullptr);
    g_app.hBtnBrowseLeft = CreateWindowExW(0, L"BUTTON", L"...",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
        0, 0, 32, 24, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_BROWSE_LEFT)), g_app.hInst, nullptr);
    g_app.hBtnSwap = CreateWindowExW(0, L"BUTTON", L"<->",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
        0, 0, 32, 24, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_SWAP)), g_app.hInst, nullptr);
    g_app.hEditRight = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
        0, 0, 100, 24, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_EDIT_RIGHT)), g_app.hInst, nullptr);
    g_app.hBtnBrowseRight = CreateWindowExW(0, L"BUTTON", L"...",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
        0, 0, 32, 24, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_BROWSE_RIGHT)), g_app.hInst, nullptr);
    g_app.hCmbLang = CreateWindowExW(0, WC_COMBOBOXW, L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS,
        0, 0, 96, 180, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_CMB_LANG)), g_app.hInst, nullptr);

    for (size_t i = 0; i < static_cast<size_t>(Lang::COUNT); ++i) {
        SendMessageW(g_app.hCmbLang, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(kLangTable[i].nativeName));
    }
    SendMessageW(g_app.hCmbLang, CB_SETCURSEL, static_cast<WPARAM>(g_app.lang), 0);

    g_app.hBtnCompare = CreateWindowExW(0, L"BUTTON", tr.btnCompare,
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
        0, 0, 140, 30, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_COMPARE)), g_app.hInst, nullptr);
    g_app.hChkAsymmetric = CreateWindowExW(0, L"BUTTON", tr.chkAsymmetric,
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX | BS_MULTILINE,
        0, 0, 240, 34, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_CHK_ASYMMETRIC)), g_app.hInst, nullptr);

    g_app.hGrpShow = CreateWindowExW(0, L"BUTTON", tr.grpShow,
        WS_CHILD | WS_VISIBLE | BS_GROUPBOX,
        0, 0, 300, 70, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_GRP_SHOW)), g_app.hInst, nullptr);

    g_app.hBtnShowL2R = CreateWindowExW(0, L"BUTTON", tr.showL2R,
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX | BS_PUSHLIKE,
        0, 0, 60, 40, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_SHOW_L2R)), g_app.hInst, nullptr);
    g_app.hBtnShowEq = CreateWindowExW(0, L"BUTTON", tr.showEq,
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX | BS_PUSHLIKE,
        0, 0, 60, 40, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_SHOW_EQ)), g_app.hInst, nullptr);
    g_app.hBtnShowDiff = CreateWindowExW(0, L"BUTTON", tr.showDiff,
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX | BS_PUSHLIKE,
        0, 0, 60, 40, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_SHOW_DIFF)), g_app.hInst, nullptr);
    g_app.hBtnShowR2L = CreateWindowExW(0, L"BUTTON", tr.showR2L,
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX | BS_PUSHLIKE,
        0, 0, 60, 40, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_SHOW_R2L)), g_app.hInst, nullptr);

    g_app.hBtnShowDups = CreateWindowExW(0, L"BUTTON", tr.showDups,
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX | BS_PUSHLIKE,
        0, 0, 80, 20, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_SHOW_DUPS)), g_app.hInst, nullptr);
    g_app.hBtnShowSingles = CreateWindowExW(0, L"BUTTON", tr.showSingles,
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX | BS_PUSHLIKE,
        0, 0, 80, 20, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_SHOW_SINGLES)), g_app.hInst, nullptr);

    g_app.hBtnSync = CreateWindowExW(0, L"BUTTON", tr.btnSync,
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
        0, 0, 120, 30, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_SYNC)), g_app.hInst, nullptr);
    g_app.hBtnClose = CreateWindowExW(0, L"BUTTON", tr.btnClose,
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
        0, 0, 120, 28, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_CLOSE)), g_app.hInst, nullptr);

    g_app.hLblExt = CreateWindowExW(0, L"STATIC", tr.lblExtensions,
        WS_CHILD | WS_VISIBLE | SS_CENTERIMAGE,
        0, 0, 82, 22, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_LBL_EXT)), g_app.hInst, nullptr);
    g_app.hBtnExtAll = CreateWindowExW(0, L"BUTTON", tr.btnExtAll,
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX | BS_PUSHLIKE,
        0, 0, 62, 24, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_EXT_ALL)), g_app.hInst, nullptr);

    g_app.hListView = CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | LVS_REPORT | LVS_OWNERDATA | LVS_SHOWSELALWAYS,
        0, 0, 400, 300, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_LISTVIEW)), g_app.hInst, nullptr);
    ListView_SetExtendedListViewStyle(g_app.hListView,
        LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_DOUBLEBUFFER);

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
        0, 0, 200, 20, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_PROGRESS)), g_app.hInst, nullptr);
    g_app.hStatusLabel = CreateWindowExW(0, L"STATIC", L"",
        WS_CHILD | WS_VISIBLE | SS_LEFT | SS_CENTERIMAGE | SS_ENDELLIPSIS,
        0, 0, 400, 22, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_STATUS_LABEL)), g_app.hInst, nullptr);

    // Floating Autocomplete ListBox popup (shared across main edits and picker edit)
    g_app.hAcPopup = CreateWindowExW(
        WS_EX_TOOLWINDOW,
        L"LISTBOX",
        L"",
        WS_POPUP | WS_BORDER | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT,
        0, 0, 300, 140,
        hwnd,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_AC_POPUP)),
        g_app.hInst, nullptr);

    for (HWND ctrl : {
        g_app.hEditLeft, g_app.hBtnBrowseLeft, g_app.hBtnSwap, g_app.hEditRight, g_app.hBtnBrowseRight, g_app.hCmbLang,
        g_app.hBtnCompare, g_app.hChkAsymmetric, g_app.hGrpShow,
        g_app.hBtnShowL2R, g_app.hBtnShowEq, g_app.hBtnShowDiff, g_app.hBtnShowR2L,
        g_app.hBtnShowDups, g_app.hBtnShowSingles, g_app.hBtnSync, g_app.hBtnClose,
        g_app.hLblExt, g_app.hBtnExtAll, g_app.hListView, g_app.hStatusLabel, g_app.hAcPopup
    }) {
        SendMessageW(ctrl, WM_SETFONT, reinterpret_cast<WPARAM>(g_app.hFont), TRUE);
    }

    SendMessageW(g_app.hBtnShowL2R, BM_SETCHECK, BST_CHECKED, 0);
    SendMessageW(g_app.hBtnShowEq, BM_SETCHECK, BST_UNCHECKED, 0);
    SendMessageW(g_app.hBtnShowDiff, BM_SETCHECK, BST_CHECKED, 0);
    SendMessageW(g_app.hBtnShowR2L, BM_SETCHECK, BST_CHECKED, 0);
    SendMessageW(g_app.hBtnShowDups, BM_SETCHECK, BST_CHECKED, 0);
    SendMessageW(g_app.hBtnShowSingles, BM_SETCHECK, BST_CHECKED, 0);
    SendMessageW(g_app.hBtnExtAll, BM_SETCHECK, BST_CHECKED, 0);

    DragAcceptFiles(hwnd, TRUE);
    DragAcceptFiles(g_app.hEditLeft, TRUE);
    DragAcceptFiles(g_app.hEditRight, TRUE);

    SetWindowSubclass(g_app.hEditLeft, PathEditSubclassProc, 1, 0);
    SetWindowSubclass(g_app.hEditRight, PathEditSubclassProc, 1, 0);
    SetWindowSubclass(g_app.hListView, ListViewSubclassProc, 1, 0);
    SetWindowSubclass(g_app.hAcPopup, AutoCompleteListSubclassProc, 1, 0);

    UpdateStatusLabel();
}

void ApplyMainTheme() {
    const bool dark = g_app.darkMode;
    SetClassLongPtrW(
        g_app.hMain,
        GCLP_HBRBACKGROUND,
        dark ? reinterpret_cast<LONG_PTR>(g_app.hBrushDarkBg) : static_cast<LONG_PTR>(COLOR_3DFACE + 1));
    ApplyDwmDarkTitleBar(g_app.hMain, dark);

    SetControlFlatBorder(g_app.hEditLeft, dark);
    SetControlFlatBorder(g_app.hEditRight, dark);

    const wchar_t* btnTheme = dark ? L"DarkMode_Explorer" : nullptr;
    const wchar_t* editTheme = dark ? L"DarkMode_CFD" : nullptr;
    ApplyUxTheme(g_app.hCmbLang, editTheme, nullptr);
    ApplyUxTheme(g_app.hAcPopup, btnTheme, nullptr);

    for (HWND btn : {
        g_app.hBtnBrowseLeft, g_app.hBtnSwap, g_app.hBtnBrowseRight,
        g_app.hBtnCompare, g_app.hBtnShowL2R, g_app.hBtnShowEq, g_app.hBtnShowDiff, g_app.hBtnShowR2L,
        g_app.hBtnShowDups, g_app.hBtnShowSingles, g_app.hBtnSync, g_app.hBtnClose, g_app.hBtnExtAll
    }) {
        ApplyUxTheme(btn, btnTheme, nullptr);
    }
    for (const auto& eb : g_app.extButtons) {
        ApplyUxTheme(eb.hwnd, btnTheme, nullptr);
    }

    if (dark) {
        ApplyUxTheme(g_app.hChkAsymmetric, L"", L"");
        ApplyUxTheme(g_app.hGrpShow, L"", L"");
    } else {
        ApplyUxTheme(g_app.hChkAsymmetric, nullptr, nullptr);
        ApplyUxTheme(g_app.hGrpShow, nullptr, nullptr);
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
        mmi->ptMinTrackSize.x = ScaleDpi(800);
        mmi->ptMinTrackSize.y = ScaleDpi(490);
        return 0;
    }

    case WM_SIZE:
        HideAutoCompletePopup();
        LayoutControls();
        return 0;

    case WM_MOVE:
        HideAutoCompletePopup();
        return 0;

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

    case WM_MEASUREITEM: {
        auto* mis = reinterpret_cast<MEASUREITEMSTRUCT*>(lParam);
        if (mis && mis->CtlID == IDC_CMB_LANG) {
            mis->itemHeight = static_cast<UINT>(ScaleDpi(21));
            return TRUE;
        }
        break;
    }

    case WM_DRAWITEM: {
        const auto* dis = reinterpret_cast<DRAWITEMSTRUCT*>(lParam);
        if (dis && dis->CtlID == IDC_CMB_LANG) {
            DrawOwnerLangComboItem(dis);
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
        SetTextColor(hdc, GetSysColor(COLOR_WINDOWTEXT));
        return reinterpret_cast<LRESULT>(GetSysColorBrush(COLOR_3DFACE));
    }

    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORLISTBOX: {
        if (g_app.darkMode) {
            HDC hdc = reinterpret_cast<HDC>(wParam);
            SetBkColor(hdc, DARK_EDIT_COLOR);
            SetTextColor(hdc, DARK_TEXT_COLOR);
            return reinterpret_cast<LRESULT>(g_app.hBrushDarkEdit);
        }
        break;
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

    case WM_COMMAND: {
        const int id = LOWORD(wParam);
        const int code = HIWORD(wParam);

        if (id == IDC_CMB_LANG && code == CBN_SELCHANGE) {
            const LRESULT sel = SendMessageW(g_app.hCmbLang, CB_GETCURSEL, 0, 0);
            if (sel >= 0 && sel < static_cast<LRESULT>(Lang::COUNT)) {
                g_app.lang = static_cast<Lang>(sel);
                SaveLanguagePreference(g_app.lang);
                ApplyLanguageToUi();
            }
            return 0;
        }

        if (id >= IDC_EXT_BASE && id < IDC_EXT_BASE + static_cast<int>(g_app.extButtons.size())) {
            bool anyExtChecked = false;
            for (const auto& eb : g_app.extButtons) {
                if (IsChecked(eb.hwnd)) {
                    anyExtChecked = true;
                    break;
                }
            }
            SendMessageW(g_app.hBtnExtAll, BM_SETCHECK, anyExtChecked ? BST_UNCHECKED : BST_CHECKED, 0);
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
            }
            return 0;
        }
        case IDC_BTN_BROWSE_RIGHT: {
            std::wstring picked;
            if (ShowCustomFolderPicker(hwnd, GetWindowTextStr(g_app.hEditRight), picked)) {
                g_app.acSuppressChange = true;
                SetWindowTextW(g_app.hEditRight, picked.c_str());
                g_app.acSuppressChange = false;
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
        case IDC_CHK_ASYMMETRIC:
            RecomputeAsymmetricActions();
            return 0;
        case IDC_BTN_SHOW_L2R:
        case IDC_BTN_SHOW_EQ:
        case IDC_BTN_SHOW_DIFF:
        case IDC_BTN_SHOW_R2L:
        case IDC_BTN_SHOW_DUPS:
        case IDC_BTN_SHOW_SINGLES:
            ApplyFilters();
            return 0;
        case IDC_BTN_EXT_ALL: {
            if (IsChecked(g_app.hBtnExtAll)) {
                for (const auto& eb : g_app.extButtons) {
                    SendMessageW(eb.hwnd, BM_SETCHECK, BST_UNCHECKED, 0);
                }
            } else {
                bool anyChecked = false;
                for (const auto& eb : g_app.extButtons) {
                    if (IsChecked(eb.hwnd)) {
                        anyChecked = true;
                        break;
                    }
                }
                if (!anyChecked) {
                    SendMessageW(g_app.hBtnExtAll, BM_SETCHECK, BST_CHECKED, 0);
                }
            }
            ApplyFilters();
            return 0;
        }
        case IDC_BTN_SYNC:
            StartSynchronize();
            return 0;
        case IDC_BTN_CLOSE:
            if (g_app.isSyncing.load()) {
                g_app.cancelSync.store(true);
                EnableWindow(g_app.hBtnClose, FALSE);
                SetWindowTextW(g_app.hStatusLabel, Tr().statusCancelling);
            } else {
                PostMessageW(hwnd, WM_CLOSE, 0, 0);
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
                if ((di->item.mask & LVIF_TEXT) != 0 && row < g_app.filteredIndices.size()) {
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
                    wcsncpy_s(di->item.pszText, di->item.cchTextMax, text, _TRUNCATE);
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
                return 0;
            }
            }
        } else if (nm->hwndFrom == ListView_GetHeader(g_app.hListView) && nm->code == NM_CUSTOMDRAW) {
            return HandleDarkHeaderCustomDraw(nm->hwndFrom, reinterpret_cast<NMLVCUSTOMDRAW*>(lParam));
        } else if (nm->code == NM_CUSTOMDRAW &&
                   (nm->idFrom == IDC_BTN_SHOW_L2R || nm->idFrom == IDC_BTN_SHOW_EQ ||
                    nm->idFrom == IDC_BTN_SHOW_DIFF || nm->idFrom == IDC_BTN_SHOW_R2L))
        {
            const auto* cd = reinterpret_cast<NMCUSTOMDRAW*>(lParam);
            if (cd->dwDrawStage == CDDS_PREPAINT) {
                return CDRF_NOTIFYPOSTPAINT;
            }
            if (cd->dwDrawStage == CDDS_POSTPAINT) {
                DrawColoredArrowGlyph(cd->hdc, cd->rc, static_cast<int>(nm->idFrom));
                return CDRF_DODEFAULT;
            }
        }
        break;
    }

    case WM_APP_AC_RESULTS: {
        std::unique_ptr<AutoCompleteResult> res(reinterpret_cast<AutoCompleteResult*>(lParam));
        if (res && res->generation == g_app.acGen.load(std::memory_order_relaxed)) {
            ShowAutoCompleteResults(res->targetEdit, std::move(res->suggestions));
        }
        return 0;
    }

    case WM_APP_SCAN_DONE: {
        std::unique_ptr<ScanResult> res(reinterpret_cast<ScanResult*>(lParam));
        if (g_app.workerThread.joinable()) {
            g_app.workerThread.join();
        }
        g_app.isScanning.store(false);
        SetUiBusy(false, false);

        if (!res || !res->success) {
            const LangStrings& tr = Tr();
            const std::wstring err = res ? res->errorMessage : tr.msgUnknownScanErr;
            SetWindowTextW(g_app.hStatusLabel, err.c_str());
            MessageBoxW(hwnd, err.c_str(), tr.msgScanErrTitle, MB_ICONERROR | MB_OK);
            return 0;
        }

        g_app.allItems = std::move(res->items);
        g_app.lastScanMs = res->elapsedMs;
        RebuildExtensionBar(res->uniqueExts);
        ApplyFilters();
        return 0;
    }

    case WM_APP_SYNC_PROGRESS: {
        const int done = static_cast<int>(wParam);
        const int total = static_cast<int>(lParam);
        SendMessageW(g_app.hProgress, PBM_SETPOS, static_cast<WPARAM>(done), 0);
        wchar_t buf[160]{};
        swprintf_s(buf, Tr().statusProgressFmt, done, total);
        SetWindowTextW(g_app.hStatusLabel, buf);
        return 0;
    }

    case WM_APP_SYNC_DONE: {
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
            return 0;
        }
        if (g_app.isSyncing.load()) {
            if (MessageBoxW(hwnd, Tr().msgConfirmCancelSync, L"TwinDisk", MB_YESNO | MB_ICONQUESTION) == IDYES) {
                g_app.cancelSync.store(true);
            }
            return 0;
        }
        DestroyWindow(hwnd);
        return 0;

    case WM_DESTROY:
        g_app.cancelSync.store(true);
        if (g_app.workerThread.joinable()) {
            g_app.workerThread.join();
        }
        HideAutoCompletePopup();
        RemoveWindowSubclass(g_app.hEditLeft, PathEditSubclassProc, 1);
        RemoveWindowSubclass(g_app.hEditRight, PathEditSubclassProc, 1);
        RemoveWindowSubclass(g_app.hListView, ListViewSubclassProc, 1);
        RemoveWindowSubclass(g_app.hAcPopup, AutoCompleteListSubclassProc, 1);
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
    icc.dwICC = ICC_LISTVIEW_CLASSES | ICC_TREEVIEW_CLASSES | ICC_PROGRESS_CLASS | ICC_STANDARD_CLASSES;
    InitCommonControlsEx(&icc);

    g_app.hInst = hInstance;
    g_app.lang = DetectInitialLanguage();
    g_app.darkMode = IsWindowsDarkModeEnabled();
    g_app.hBrushDarkBg = CreateSolidBrush(DARK_BG_COLOR);
    g_app.hBrushDarkEdit = CreateSolidBrush(DARK_EDIT_COLOR);
    g_app.hBrushDarkRowAlt = CreateSolidBrush(DARK_ROW_ALT_COLOR);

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
    wcMain.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_3DFACE + 1);
    wcMain.lpszClassName = MAIN_WND_CLASS;
    RegisterClassExW(&wcMain);

    WNDCLASSEXW wcPicker{};
    wcPicker.cbSize = sizeof(wcPicker);
    wcPicker.lpfnWndProc = FolderPickerWndProc;
    wcPicker.hInstance = hInstance;
    wcPicker.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wcPicker.hIcon = g_app.hIconBig;
    wcPicker.hIconSm = g_app.hIconSmall;
    wcPicker.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_3DFACE + 1);
    wcPicker.lpszClassName = PICKER_WND_CLASS;
    RegisterClassExW(&wcPicker);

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

    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv) {
        if (argc >= 2) {
            g_app.acSuppressChange = true;
            SetWindowTextW(g_app.hEditLeft, TrimPath(argv[1]).c_str());
            g_app.acSuppressChange = false;
        }
        if (argc >= 3) {
            g_app.acSuppressChange = true;
            SetWindowTextW(g_app.hEditRight, TrimPath(argv[2]).c_str());
            g_app.acSuppressChange = false;
        }
        LocalFree(argv);
    }

    ShowWindow(hMain, nCmdShow);
    UpdateWindow(hMain);

    if (argc >= 3) {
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
    return static_cast<int>(msg.wParam);
}
