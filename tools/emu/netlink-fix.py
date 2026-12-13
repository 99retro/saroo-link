# Makes Kronos's (and Yabause's: same code) netlink.c keep a call's data whole. Its network thread and the emulated
# game share the two byte buffers with no lock: the game reads a byte while the thread appends, the thread rewinds
# while the game writes, and bytes get lost, doubled or replaced (tools/emu_netlink_test.sh shows it with a plain
# socket, no SAROO Link involved). Here one mutex covers the buffers; send() and recv() run outside it on a copy.
# Usage: python3 netlink-fix.py netlink.c   (in place; refuses a netlink.c it was not made for)
import sys
p = sys.argv[1]
s = open(p).read()

def swap(old, new):
    global s
    assert s.count(old) == 1, "not the netlink.c this was made for: " + old[:60]
    s = s.replace(old, new)

swap("Netlink *NetlinkArea = NULL;", "Netlink *NetlinkArea = NULL;\n#include <pthread.h>\nstatic pthread_mutex_t nl_mtx = PTHREAD_MUTEX_INITIALIZER;  // saroo-link fix")
swap("u8 FASTCALL NetlinkReadByte(SH2_struct *context, u8*  memory,u32 addr)", "static u8 NetlinkReadByte_(SH2_struct *context, u8*  memory,u32 addr)")
swap("void FASTCALL NetlinkWriteByte(SH2_struct *context, u8* memory, u32 addr, u8 val)", "static void NetlinkWriteByte_(SH2_struct *context, u8* memory, u32 addr, u8 val)")
swap("void NetlinkExec(u32 timing)\n{", "static void NetlinkExec_(u32 timing)\n{")

swap("""            if (NetlinkArea->inbufferend == NETLINK_BUFFER_SIZE)
            {
               NetlinkArea->inbufferstart=0;
               NetlinkArea->inbufferend=1;
            }""", """            if (NetlinkArea->inbufferend == NETLINK_BUFFER_SIZE)
            {  // saroo-link fix: what is still to be sent moves to the front, instead of being written over
               u32 keep = NetlinkArea->inbufferend - NetlinkArea->inbufferstart;
               memmove((void *)NetlinkArea->inbuffer, (void *)&NetlinkArea->inbuffer[NetlinkArea->inbufferstart], keep);
               NetlinkArea->inbufferstart = 0;
               NetlinkArea->inbufferend = keep < NETLINK_BUFFER_SIZE ? keep : NETLINK_BUFFER_SIZE - 1;
            }""")

start = s.index("      if (NetlinkArea->modemstate == NL_MODEMSTATE_DATA && NetlinkArea->inbuffersize > 0")
end = s.index("   }\n\n   free(data);", start)
s = s[:start] + """      {  // saroo-link fix: the buffers only under nl_mtx, the socket calls on a copy
         static u8 chunk[NETLINK_BUFFER_SIZE];
         u32 n = 0, room;
         pthread_mutex_lock(&nl_mtx);
         if (NetlinkArea->modemstate == NL_MODEMSTATE_DATA && NetlinkArea->inbuffersize > 0 && YabSockIsWriteSet(client->sock) && NetlinkArea->thb_write_time > 1000)
            memcpy(chunk, (void *)&NetlinkArea->inbuffer[NetlinkArea->inbufferstart], n = NetlinkArea->inbufferend - NetlinkArea->inbufferstart);
         pthread_mutex_unlock(&nl_mtx);
         if (n && (bytes = YabSockSend(client->sock, chunk, n, 0)) > 0)
         {
            pthread_mutex_lock(&nl_mtx);
            NetlinkArea->inbufferstart += bytes;
            NetlinkArea->inbuffersize -= bytes;
            if (NetlinkArea->inbufferstart == NetlinkArea->inbufferend)
               NetlinkArea->inbufferstart = NetlinkArea->inbufferend = NetlinkArea->inbuffersize = 0;
            NetlinkArea->inbufferupdate = 1;
            pthread_mutex_unlock(&nl_mtx);
         }
         if (YabSockIsReadSet(client->sock))
         {
            pthread_mutex_lock(&nl_mtx);
            room = sizeof(NetlinkArea->outbuffer) - 1 - NetlinkArea->outbufferend;
            pthread_mutex_unlock(&nl_mtx);
            if (room && (bytes = YabSockReceive(client->sock, chunk, room, 0)) > 0)
            {
               pthread_mutex_lock(&nl_mtx);  // the game may have emptied and rewound the buffer meanwhile: room only grew
               memcpy((void *)&NetlinkArea->outbuffer[NetlinkArea->outbufferend], chunk, bytes);
               NetlinkArea->outbufferend += bytes;
               NetlinkArea->outbuffersize += bytes;
               NetlinkArea->outbufferupdate = 1;
               pthread_mutex_unlock(&nl_mtx);
            }
         }
      }
""" + s[end:]

s += """
// saroo-link fix: what the emulated CPU calls, one at a time with the network thread
u8 FASTCALL NetlinkReadByte(SH2_struct *context, u8* memory, u32 addr)
{
   u8 r;
   pthread_mutex_lock(&nl_mtx);
   r = NetlinkReadByte_(context, memory, addr);
   pthread_mutex_unlock(&nl_mtx);
   return r;
}

void FASTCALL NetlinkWriteByte(SH2_struct *context, u8* memory, u32 addr, u8 val)
{
   pthread_mutex_lock(&nl_mtx);
   NetlinkWriteByte_(context, memory, addr, val);
   pthread_mutex_unlock(&nl_mtx);
}

void NetlinkExec(u32 timing)
{
   pthread_mutex_lock(&nl_mtx);
   NetlinkExec_(timing);
   pthread_mutex_unlock(&nl_mtx);
}
"""
open(p, "w").write(s)
