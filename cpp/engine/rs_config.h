// RetroSync native: config.txt, the same file and format as rssync.Config
// (pys60/rssync.py), so the Python and the native app can share settings.
#ifndef RS_CONFIG_H
#define RS_CONFIG_H

#include "rs_engine.h"

#define RS_MAX_IAPS 6

class RsConfig
    {
public:
    RsConfig(RsPlatform& plat);
    ~RsConfig();
    RsStr path;
    RsStr server;
    int port;
    RsStr device;
    RsStr name;
    RsStr key;
    int autoSync;
    int interval;          // minutes, 0 = off
    int chunk;
    int iap;               // native only: the access point used last, 0 = ask
    // native only: the Wi-Fi access points that worked, the last used first
    // ("iaps = 12,7,3"); a sync tries them all before it asks
    int iaps[RS_MAX_IAPS];
    int iapCount;
    RsStr serverName;      // native only: the server's name from its pairing QR
    int generatedDevice;   // Load() made up a new device id (save it)
    RsVec<RsFolder*> folders;

    // where this app keeps its sync history and trash (not shared with the
    // Python app: <config dir>/native-data)
    void StateDir(RsStr& out) const;
    int Load();            // 0 ok (a missing file is ok too)
    int Save();
    void MakeDevice();
    RsFolder* Folder(const char* folderName) const;
    int IndexOf(const char* folderName) const;
    void AddFolder(RsFolder* f) { folders.Append(f); }
    void RemoveFolder(int i);
    void ClearFolders();
    // an access point that worked: first in the list; true when that changed it
    bool UseIap(int id);
    void ForgetIaps();
private:
    void AddIap(int id);
    void Set(const RsStr& k, const RsStr& v);
    RsPlatform& iPlat;
    RsConfig(const RsConfig&);
    RsConfig& operator=(const RsConfig&);
    };

#endif
