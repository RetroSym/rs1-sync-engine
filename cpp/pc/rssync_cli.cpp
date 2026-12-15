// RetroSync native: command-line driver for the portable engine, so
// tests/test_native.py can run it against the real retrosyncd.
//
//   rssync_cli sync --host H --port P --key K --device D --folder NAME
//              --local DIR --mode twoway|sendonly|receiveonly --state DIR
//              [--ignores "a,b"] [--chunk N] [--pipeline N] [--cancel-after N]
//              [--mirror-delete 0|1] [--approve N]   (deleted on Android -> trash)
//   rssync_cli enc PATH... | dec TEXT...
//   rssync_cli discover --port P [--timeout MS] [--extra HOST]
//   rssync_cli probe --host H --port P --key K --device D --folder NAME
//   rssync_cli locate --host H --port P --key K --device D --folder NAME [--name N] [--dport P]
//   rssync_cli sync ... --robust 1 [--name N] [--dport P] [--quick S]: the way the
//              apps run it (rs_sync_folder: find a server that moved, reconnect);
//              also prints "TARGET host port moved" 
//   rssync_cli config IN OUT           load IN, print it, save it as OUT
//   rssync_cli folders norm PATH...    phone path normalising (rs_folders)
//   rssync_cli folders safe TEXT...    server folder name made safe
//   rssync_cli folders auto PHONE PATH automatic server folder name
//   rssync_cli folders check CONFIG EXCEPT PATH...   safety check per path
//              (RS_CFG_AS=E:\\RetroSync\\config.txt: config.txt's phone path)
//   rssync_cli folders presets CONFIG PRESENT...     what "Add common folders"
//              offers (PRESENT: phone paths that exist)
//   rssync_cli folders add IN OUT MODE PATH...       add each path with an
//              automatic name (as "Add common folders" does), save as OUT
//
// sync prints "STATS ...", "MIRROR deleted pending kept blocked" and one "ERR rel<TAB>msg" line per failed file;
// exit code 0 = ran (maybe with file errors), 2 = SyncError, 3 = cancelled.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../engine/rs_config.h"
#include "../engine/rs_folders.h"
#include "rs_posix.h"

class CliCallbacks : public RsCallbacks
    {
public:
    CliCallbacks(int cancelAfter) : iCancelAfter(cancelAfter), iCalls(0), iTicks(0) {}
    bool Cancelled()
        {
        iCalls++;
        return iCancelAfter >= 0 && iCalls > iCancelAfter;
        }
    void Progress(const char*, int, rs_i64, rs_i64, rs_i64, rs_i64) { iTicks++; }
    int iCancelAfter;
    int iCalls;
    int iTicks;
    };

static const char* arg(int argc, char** argv, const char* name, const char* def)
    {
    for (int i = 0; i + 1 < argc; i++)
        {
        if (!strcmp(argv[i], name))
            return argv[i + 1];
        }
    return def;
    }

static int print_result(int r, RsSession& s)
    {
    if (r == RS_ESYNC)
        {
        printf("ERROR %s\n", s.error.c());
        return 2;
        }
    if (r == RS_ECANCEL)
        {
        printf("CANCELLED\n");
        return 3;
        }
    RsStats& st = s.stats;
    printf("STATS %d %d %lld %lld %d %d %d\n", st.sent, st.got, st.bytesSent, st.bytesGot,
           st.deletedLocal, st.deletedRemote, st.conflicts);
    printf("MIRROR %d %d %d %d\n", st.mirrorDeleted, st.mirrorPending, st.mirrorKept,
           st.mirrorBlocked);
    for (int i = 0; i < st.errors.Count(); i++)
        printf("ERR %s\t%s\n", st.errors[i]->rel.c(), st.errors[i]->msg.c());
    RsStr sum;
    st.Summary(sum);
    printf("SUMMARY %s\n", sum.c());
    printf("SERVER %s\n", s.serverName.c());
    return 0;
    }

static int cmd_sync_robust(int argc, char** argv, PosixPlatform& plat, RsFolder& f,
                           CliCallbacks& cb)
    {
    RsTarget t(arg(argc, argv, "--host", "127.0.0.1"), atoi(arg(argc, argv, "--port", "8388")),
               arg(argc, argv, "--name", ""));
    t.discoveryPort = atoi(arg(argc, argv, "--dport", "8389"));
    t.quickTimeout = atoi(arg(argc, argv, "--quick", "12"));
    RsSession* s = 0;
    int r = rs_sync_folder(plat, t, f, arg(argc, argv, "--key", ""), arg(argc, argv, "--device", "pc"),
                           arg(argc, argv, "--state", "state"), &cb,
                           atoi(arg(argc, argv, "--chunk", "32768")),
                           atoi(arg(argc, argv, "--pipeline", "3")),
                           atoi(arg(argc, argv, "--approve", "0")), s);
    printf("TARGET %s %d %d\n", t.host.c(), t.port, t.moved ? 1 : 0);
    if (!s)
        {
        printf("ERROR out of memory\n");
        return 2;
        }
    int code = print_result(r, *s);
    delete s;
    return code;
    }

static int cmd_sync(int argc, char** argv)
    {
    PosixPlatform plat(getenv("RS_LOG") != 0);
    RsFolder f;
    f.name = arg(argc, argv, "--folder", "photos");
    f.local = arg(argc, argv, "--local", ".");
    f.mode = rs_mode_from(arg(argc, argv, "--mode", "twoway"));
    f.SetIgnores(arg(argc, argv, "--ignores", ""));
    f.mirrorDelete = atoi(arg(argc, argv, "--mirror-delete", "0"));
    CliCallbacks cb(atoi(arg(argc, argv, "--cancel-after", "-1")));
    if (atoi(arg(argc, argv, "--robust", "0")))
        return cmd_sync_robust(argc, argv, plat, f, cb);
    RsSession s(plat, arg(argc, argv, "--host", "127.0.0.1"),
                atoi(arg(argc, argv, "--port", "8388")), arg(argc, argv, "--key", ""),
                arg(argc, argv, "--device", "pc"), f, arg(argc, argv, "--state", "state"),
                &cb, atoi(arg(argc, argv, "--chunk", "32768")),
                atoi(arg(argc, argv, "--pipeline", "3")));
    s.mirrorApproved = atoi(arg(argc, argv, "--approve", "0"));
    int r = s.Run();
    if (r == RS_ESYNC)
        {
        printf("ERROR %s\n", s.error.c());
        return 2;
        }
    if (r == RS_ECANCEL)
        {
        printf("CANCELLED\n");
        return 3;
        }
    RsStats& st = s.stats;
    printf("STATS %d %d %lld %lld %d %d %d\n", st.sent, st.got, st.bytesSent, st.bytesGot,
           st.deletedLocal, st.deletedRemote, st.conflicts);
    printf("MIRROR %d %d %d %d\n", st.mirrorDeleted, st.mirrorPending, st.mirrorKept,
           st.mirrorBlocked);
    for (int i = 0; i < st.errors.Count(); i++)
        printf("ERR %s\t%s\n", st.errors[i]->rel.c(), st.errors[i]->msg.c());
    RsStr sum;
    st.Summary(sum);
    printf("SUMMARY %s\n", sum.c());
    printf("SERVER %s\n", s.serverName.c());
    return 0;
    }

static int cmd_discover(int argc, char** argv)
    {
    PosixPlatform plat(false);
    RsVec<RsStr> extra;
    const char* e = arg(argc, argv, "--extra", 0);
    if (e)
        extra.Append(RsStr(e));
    RsVec<RsServerInfo*> found;
    rs_discover(plat, atoi(arg(argc, argv, "--port", "8389")),
                atoi(arg(argc, argv, "--timeout", "2000")), &extra, found, 0);
    for (int i = 0; i < found.Count(); i++)
        {
        printf("FOUND %s\t%s\t%d\n", found[i]->name.c(), found[i]->host.c(), found[i]->port);
        delete found[i];
        }
    return 0;
    }

static int cmd_probe(int argc, char** argv)
    {
    PosixPlatform plat(false);
    RsStr out;
    int r = rs_probe(plat, arg(argc, argv, "--host", "127.0.0.1"),
                     atoi(arg(argc, argv, "--port", "8388")), arg(argc, argv, "--key", ""),
                     arg(argc, argv, "--device", "pc"), arg(argc, argv, "--folder", "photos"),
                     out);
    printf("%s %s\n", r == RS_OK ? "OK" : "ERROR", out.c());
    return r == RS_OK ? 0 : 2;
    }

// bcast ADDR MASK [ADDR MASK ...]: one broadcast address per pair, "-" if none
static int cmd_bcast(int argc, char** argv)
    {
    for (int i = 2; i + 1 < argc; i += 2)
        {
        RsStr out;
        rs_bcast_addr(argv[i], argv[i + 1], out);
        printf("%s\n", out.Empty() ? "-" : out.c());
        }
    return 0;
    }

static int cmd_locate(int argc, char** argv)
    {
    PosixPlatform plat(getenv("RS_LOG") != 0);
    RsStr host, out;
    int port = 0;
    int r = rs_locate(plat, arg(argc, argv, "--host", "127.0.0.1"),
                      atoi(arg(argc, argv, "--port", "8388")), arg(argc, argv, "--key", ""),
                      arg(argc, argv, "--device", "pc"), arg(argc, argv, "--folder", "photos"),
                      arg(argc, argv, "--name", ""), host, port, out, 0,
                      atoi(arg(argc, argv, "--dport", "8389")));
    if (r == RS_OK)
        printf("FOUND %s %d %s\n", host.c(), port, out.c());
    else
        printf("ERROR %s\n", out.c());
    return r == RS_OK ? 0 : 2;
    }

static int cmd_config(int argc, char** argv)
    {
    if (argc < 4)
        return 1;
    PosixPlatform plat(false);
    RsConfig c(plat);
    c.path = argv[2];
    c.Load();
    printf("server=%s\nport=%d\ndevice=%s\nname=%s\nkey=%s\nauto_sync=%d\ninterval=%d\n"
           "chunk=%d\n", c.server.c(), c.port, c.device.c(), c.name.c(), c.key.c(),
           c.autoSync, c.interval, c.chunk);
    if (!c.serverName.Empty())
        printf("server_name=%s\n", c.serverName.c());
    for (int i = 0; i < c.folders.Count(); i++)
        {
        RsStr ign;
        c.folders[i]->IgnoresText(ign);
        printf("folder=%s|%s|%s|%s\n", c.folders[i]->name.c(), c.folders[i]->local.c(),
               rs_mode_name(c.folders[i]->mode), ign.c());
        if (c.folders[i]->mirrorDelete)
            printf("mirror_delete=%s\n", c.folders[i]->name.c());
        }
    // extra arguments: access points that worked, in the order the syncs used them
    for (int i = 4; i < argc; i++)
        {
        if (!strcmp(argv[i], "forget"))
            c.ForgetIaps();
        else
            c.UseIap(atoi(argv[i]));
        }
    if (c.iapCount)
        {
        printf("iap=%d\niaps=", c.iap);
        for (int i = 0; i < c.iapCount; i++)
            printf(i ? ",%d" : "%d", c.iaps[i]);
        printf("\n");
        }
    c.path = argv[3];
    return c.Save() == 0 ? 0 : 2;
    }

static const char* check_name(int code)
    {
    static const char* const names[] = { "ok", "bad", "root", "system", "appdata", "same",
                                         "inside", "contains" };
    return code >= 0 && code < 8 ? names[code] : "?";
    }

static int cmd_folders(int argc, char** argv)
    {
    if (argc < 3)
        return 1;
    const char* sub = argv[2];
    PosixPlatform plat(false);
    if (!strcmp(sub, "norm"))
        {
        for (int i = 3; i < argc; i++)
            {
            RsStr out;
            bool ok = rs_local_norm(argv[i], out);
            printf("%s\n", ok ? out.c() : "<bad>");
            }
        return 0;
        }
    if (!strcmp(sub, "safe"))
        {
        for (int i = 3; i < argc; i++)
            {
            RsStr out;
            rs_folder_safe(argv[i], out);
            printf("%s\n", out.c());
            }
        return 0;
        }
    if (!strcmp(sub, "auto") && argc == 5)
        {
        RsStr out;
        rs_folder_auto_name(argv[3], argv[4], out);
        printf("%s\n", out.c());
        return 0;
        }
    if (argc < 4)
        return 1;
    RsConfig c(plat);
    c.path = argv[3];
    c.Load();
    // where config.txt would be on the phone (the check refuses its folder)
    if (getenv("RS_CFG_AS"))
        c.path = getenv("RS_CFG_AS");
    if (!strcmp(sub, "check") && argc >= 5)
        {
        int except = atoi(argv[4]);
        for (int i = 5; i < argc; i++)
            {
            int other = -1;
            int code = rs_local_check(c, argv[i], except, &other);
            printf("%s %d\n", check_name(code), other);
            }
        return 0;
        }
    if (!strcmp(sub, "presets"))
        {
        bool present[32];
        for (int p = 0; p < rs_preset_count() && p < 32; p++)
            {
            present[p] = false;
            for (int i = 4; i < argc; i++)
                {
                if (!strcmp(argv[i], rs_preset(p).path))
                    present[p] = true;
                }
            }
        RsVec<int> offer, skipped;
        rs_presets_offer(c, present, offer, skipped);
        for (int i = 0; i < offer.Count(); i++)
            printf("offer %s|%s|%d\n", rs_preset(offer[i]).path, rs_preset(offer[i]).label,
                   rs_preset(offer[i]).ticked);
        for (int i = 0; i < skipped.Count(); i++)
            printf("skip %s\n", rs_preset(skipped[i]).path);
        return 0;
        }
    if (!strcmp(sub, "add") && argc >= 6)
        {
        int mode = rs_mode_from(argv[5]);
        for (int i = 6; i < argc; i++)
            {
            int r = rs_folder_add_auto(c, argv[i], mode);
            if (r >= 0)
                printf("added %s|%s\n", c.folders[r]->name.c(), c.folders[r]->local.c());
            else
                printf("refused %s\n", check_name(-r));
            }
        c.path = argv[4];
        return c.Save() == 0 ? 0 : 2;
        }
    return 1;
    }

int main(int argc, char** argv)
    {
    if (argc < 2)
        {
        fprintf(stderr, "usage: rssync_cli sync|enc|dec|discover|probe|config ...\n");
        return 1;
        }
    const char* cmd = argv[1];
    if (!strcmp(cmd, "sync"))
        return cmd_sync(argc, argv);
    if (!strcmp(cmd, "discover"))
        return cmd_discover(argc, argv);
    if (!strcmp(cmd, "probe"))
        return cmd_probe(argc, argv);
    if (!strcmp(cmd, "locate"))
        return cmd_locate(argc, argv);
    if (!strcmp(cmd, "bcast"))
        return cmd_bcast(argc, argv);
    if (!strcmp(cmd, "config"))
        return cmd_config(argc, argv);
    if (!strcmp(cmd, "folders"))
        return cmd_folders(argc, argv);
    if (!strcmp(cmd, "enc") || !strcmp(cmd, "dec"))
        {
        for (int i = 2; i < argc; i++)
            {
            RsStr out;
            if (cmd[0] == 'e')
                rs_enc(argv[i], out);
            else if (!rs_dec(argv[i], out))
                out = "<bad>";
            printf("%s\n", out.c());
            }
        return 0;
        }
    if (!strcmp(cmd, "match") && argc == 4)
        {
        printf("%d\n", rs_match(argv[2], argv[3]) ? 1 : 0);
        return 0;
        }
    if (!strcmp(cmd, "ignores") && argc >= 4)
        {
        RsFolder f;
        f.SetIgnores(argv[2]);
        for (int i = 3; i < argc; i++)
            printf("%d\n", f.Ignores(argv[i]) ? 1 : 0);
        return 0;
        }
    fprintf(stderr, "unknown command %s\n", cmd);
    return 1;
    }
