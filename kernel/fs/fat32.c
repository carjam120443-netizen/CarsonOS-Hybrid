#include <stdint.h>
#include "../include/ata.h"
#include "../include/fat32.h"
#define SS 512u
#define EOC 0x0FFFFFF8u
#define BAD 0x0FFFFFF7u
static uint8_t sec[SS],fb[SS];
static uint32_t vol,volsz,fatl,fatsz,data,root,clusters,spc,fatcount;
static int mounted;
typedef void (*fs_write_progress_fn)(uint32_t,uint32_t);
static fs_write_progress_fn write_progress_hook;
static const char *msg="not initialized";
static uint16_t r16(const uint8_t*p){return(uint16_t)(p[0]|((uint16_t)p[1]<<8));}
static uint32_t r32(const uint8_t*p){return(uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);}
static int p2(uint32_t x){return x&&!(x&(x-1));}
static int readrel(uint32_t n,uint8_t*b){return n<volsz&&vol<=0xFFFFFFFFu-n&&ata_read_sector(vol+n,b);}
static int bpb(const uint8_t*b){
 if(b[510]!=0x55||b[511]!=0xAA||r16(b+11)!=SS||!p2(b[13])||b[13]>128||r16(b+17)!=0||r16(b+22)!=0)return 0;
 uint32_t res=r16(b+14),nf=b[16],fs=r32(b+36),total=r32(b+32);if(!total)total=r16(b+19);
 if(r16(b+40)&0x0080u)return 0; /* Refuse disabled FAT mirroring: writes update every FAT copy. */
 if(!res||!nf||nf>2||!fs||!total||r16(b+42))return 0;
 uint32_t rt=r32(b+44);uint64_t first=(uint64_t)res+(uint64_t)nf*fs;
 if(first>=total||rt<2||rt>=0x0FFFFFF0u)return 0;
 uint32_t count=(uint32_t)((total-first)/b[13]);if(!count||count>0x0FFFFFF5u||rt>=count+2u)return 0;
 volsz=total;spc=b[13];fatsz=fs;fatl=res;fatcount=nf;data=(uint32_t)first;root=rt;clusters=count;return 1;
}
int fs_init(void){
 mounted=0;msg="primary-master ATA disk not detected";if(!ata_is_ready())return 0;
 if(!ata_read_sector(0,sec)){msg="cannot read disk sector zero";return 0;}
 uint32_t part=0;
 if(sec[510]==0x55&&sec[511]==0xAA)for(unsigned i=0;i<4;++i){const uint8_t*p=sec+446+i*16;uint8_t t=p[4];if(t==0x0B||t==0x0C||t==0x1B||t==0x1C){part=r32(p+8);if(part)break;}}
 vol=part;if(!ata_read_sector(vol,sec)){msg="cannot read volume boot sector";return 0;}
 if(!bpb(sec)){if(!part||!ata_read_sector(0,sec)||!bpb(sec)){msg="no supported FAT32 volume found";return 0;}vol=0;}
 if(vol>ata_sector_count()||volsz>ata_sector_count()-vol){msg="FAT32 volume exceeds disk capacity";return 0;}
 mounted=1;msg="FAT32 mounted read-write";return 1;
}
static int fat_get(uint32_t c,uint32_t *value){if(!value||c<2||c>=clusters+2u)return 0;uint32_t off=c*4u,si=off/SS;if(si>=fatsz||!readrel(fatl+si,fb))return 0;*value=r32(fb+off%SS)&0x0FFFFFFFu;return 1;}
static uint32_t nextc(uint32_t c){uint32_t value=0;return fat_get(c,&value)?value:0;}
static uint32_t clsec(uint32_t c){if(c<2||c>=clusters+2u)return 0xFFFFFFFFu;uint64_t x=(uint64_t)data+(uint64_t)(c-2u)*spc;return x>0xFFFFFFFFu?0xFFFFFFFFu:(uint32_t)x;}
static int shortname(const char*s,uint8_t out[11]){
 for(unsigned i=0;i<11;++i)out[i]=' ';
 unsigned base=0,ext=0;int dot=0,any=0;
 while(*s){char c=*s++;if(c=='.'){if(dot)return 0;dot=1;continue;}if(c>='a'&&c<='z')c=(char)(c-32);if(c<'!'||c>'~'||c=='"'||c=='*'||c=='+'||c==','||c==':'||c==';'||c=='<'||c=='='||c=='>'||c=='?'||c=='['||c=='\\'||c==']'||c=='|')return 0;if(!dot){if(base>=8)return 0;out[base++]=(uint8_t)c;}else{if(ext>=3)return 0;out[8+ext++]=(uint8_t)c;}any=1;}
 return any&&base;
}
static uint8_t lfn_sum(const uint8_t*n){uint8_t s=0;for(unsigned i=0;i<11;++i)s=(uint8_t)(((s&1u)?0x80u:0u)+(s>>1)+n[i]);return s;}
static int eqname(const char*a,const char*b){while(*a&&*b){char x=*a++,y=*b++;if(x>='a'&&x<='z')x=(char)(x-32);if(y>='a'&&y<='z')y=(char)(y-32);if(x!=y)return 0;}return *a==0&&*b==0;}
struct ent{uint32_t cluster,size;uint8_t attr;uint32_t entry_sector;uint16_t entry_offset;};
static int lookup(uint32_t dir,const char*wanted,struct ent*out){
 uint8_t sn[11];int has_short=shortname(wanted,sn);uint32_t c=dir;
 for(uint32_t chain=0;chain<clusters;++chain){uint32_t first=clsec(c);if(first==0xFFFFFFFFu)return 0;char lfn[256]={0};uint8_t sum=0;int active=0;
  for(uint32_t s=0;s<spc;++s){if(!readrel(first+s,sec))return 0;for(unsigned o=0;o<SS;o+=32){const uint8_t*e=sec+o;if(!e[0])return 0;if(e[0]==0xE5){active=0;continue;}
    if(e[11]==0x0F){unsigned seq=e[0]&0x1Fu;if(!seq||seq>20){active=0;continue;}if(e[0]&0x40u){for(unsigned z=0;z<sizeof(lfn);++z)lfn[z]=0;sum=e[13];active=1;}if(!active||e[13]!=sum)continue;static const uint8_t pos[13]={1,3,5,7,9,14,16,18,20,22,24,28,30};for(unsigned k=0;k<13;++k){uint16_t ch=r16(e+pos[k]);unsigned at=(seq-1u)*13u+k;if(at<255){if(ch==0||ch==0xFFFF)lfn[at]=0;else lfn[at]=(char)(ch<128?ch:'?');}}continue;}
    int match=0;if(has_short){unsigned k=0;while(k<11&&e[k]==sn[k])++k;if(k==11)match=1;}if(active&&sum==lfn_sum(e)&&eqname(wanted,lfn))match=1;active=0;
    if(match){out->cluster=((uint32_t)r16(e+20)<<16)|r16(e+26);out->size=r32(e+28);out->attr=e[11];out->entry_sector=first+s;out->entry_offset=(uint16_t)o;return 1;}
   }}
  uint32_t n=nextc(c);if(n>=EOC||n==BAD||n<2)return 0;c=n;
 }return 0;
}
int fs_read_file(const char *path, uint8_t *out, uint32_t cap, uint32_t *size_out) {
    if (size_out) {
        *size_out = 0;
    }

    if (!mounted || !path || !out || !cap) {
        return 0;
    }

    while (*path == '/') {
        ++path;
    }

    uint32_t dir = root;
    struct ent e = {0};

    while (*path) {
        char component[256];
        unsigned len = 0;

        while (path[len] && path[len] != '/') {
            if (len >= 255) {
                return 0;
            }
            component[len] = path[len];
            ++len;
        }
        component[len] = 0;
        path += len;

        int more = 0;
        while (*path == '/') {
            ++path;
            more = 1;
        }

        if (!lookup(dir, component, &e)) {
            return 0;
        }

        if (more) {
            if (!(e.attr & 0x10) || e.cluster < 2) {
                return 0;
            }
            dir = e.cluster;
        } else {
            if ((e.attr & 0x10) || e.size > cap || (e.size && e.cluster < 2)) {
                return 0;
            }

            uint32_t left = e.size;
            uint32_t pos = 0;
            uint32_t c = e.cluster;

            for (uint32_t chain = 0; left && chain < clusters; ++chain) {
                uint32_t first = clsec(c);
                if (first == 0xFFFFFFFFu) {
                    return 0;
                }

                for (uint32_t s = 0; s < spc && left; ++s) {
                    if (!readrel(first + s, sec)) {
                        return 0;
                    }

                    uint32_t n = left < SS ? left : SS;
                    for (uint32_t i = 0; i < n; ++i) {
                        out[pos + i] = sec[i];
                    }
                    pos += n;
                    left -= n;
                }

                if (left) {
                    uint32_t next = nextc(c);
                    if (next >= EOC || next == BAD || next < 2) {
                        return 0;
                    }
                    c = next;
                }
            }

            if (left) {
                return 0;
            }

            if (size_out) {
                *size_out = e.size;
            }
            return 1;
        }
    }

    return 0;
}
int fs_is_mounted(void){return mounted;}
uint32_t fs_volume_sectors(void){return mounted?volsz:0;}
const char*fs_status(void){return msg;}


/* All filesystem writes go through this checked, volume-relative path. */
static int writerel(uint32_t n,const uint8_t *b){
    if(!mounted||!b||n>=volsz||vol>0xFFFFFFFFu-n)return 0;
    uint32_t lba=vol+n;
    if(lba>=ata_sector_count())return 0;
    return ata_write_sector(lba,b);
}
static int fat_set(uint32_t cluster,uint32_t value){
    if(cluster<2||cluster>=clusters+2u)return 0;
    uint32_t off=cluster*4u,si=off/SS,pos=off%SS;
    if(si>=fatsz)return 0;
    for(uint32_t f=0;f<fatcount;++f){
        uint32_t rel=fatl+f*fatsz+si;
        if(!readrel(rel,fb))return 0;
        fb[pos]=(uint8_t)value;
        fb[pos+1]=(uint8_t)(value>>8);
        fb[pos+2]=(uint8_t)(value>>16);
        fb[pos+3]=(uint8_t)((fb[pos+3]&0xF0u)|((value>>24)&0x0Fu));
        if(!writerel(rel,fb))return 0;
    }
    return 1;
}
static int find_free_cluster(uint32_t start,uint32_t *found){
    if(!found)return 0;
    for(uint32_t c=start;c<clusters+2u;++c){
        uint32_t n=0;
        if(!fat_get(c,&n))return 0;
        if(n==0){*found=c;return 1;}
    }
    return 0;
}
static void release_chain(uint32_t first){
    uint32_t c=first;
    for(uint32_t i=0;i<clusters&&c>=2&&c<clusters+2u;++i){
        uint32_t n=nextc(c);
        if(!fat_set(c,0))return;
        if(n>=EOC||n==BAD||n<2)return;
        c=n;
    }
}
static int allocate_chain(uint32_t count,uint32_t *first){
    if(!first)return 0;
    *first=0;
    if(!count)return 1;
    uint32_t head=0,tail=0;
    for(uint32_t i=0;i<count;++i){
        uint32_t c=0;
        if(!find_free_cluster(2,&c)){release_chain(head);return 0;}
        if(!fat_set(c,EOC)){release_chain(head);return 0;}
        if(!head)head=c;
        if(tail&&!fat_set(tail,c)){release_chain(head);return 0;}
        tail=c;

    }
    *first=head;
    return 1;
}
static int write_file_data(uint32_t first,const uint8_t *data_in,uint32_t size){
    uint32_t left=size,c=first,pos=0;
    uint32_t cluster_bytes=spc*SS;
    for(uint32_t chain=0;left&&chain<clusters;++chain){
        uint32_t base=clsec(c);
        if(base==0xFFFFFFFFu)return 0;
        for(uint32_t s=0;s<spc&&left;++s){
            for(uint32_t i=0;i<SS;++i)sec[i]=0;
            uint32_t n=left<SS?left:SS;
            for(uint32_t i=0;i<n;++i)sec[i]=data_in[pos+i];
            if(!writerel(base+s,sec))return 0;
            pos+=n;left-=n;
            if(write_progress_hook)write_progress_hook(pos,size);
        }
        if(left){
            uint32_t nx=nextc(c);
            if(nx>=EOC||nx==BAD||nx<2)return 0;
            c=nx;
        }
        (void)cluster_bytes;
    }
    return left==0;
}
static int resolve_dir(const char *path,uint32_t *out){
    if(!out)return 0;
    uint32_t dir=root;
    while(*path=='/')++path;
    while(*path){
        char part[256];unsigned n=0;
        while(path[n]&&path[n]!='/'){
            if(n>=255)return 0;
            part[n]=path[n];++n;
        }
        part[n]=0;path+=n;
        while(*path=='/')++path;
        struct ent e={0};
        if(!lookup(dir,part,&e)||!(e.attr&0x10)||e.cluster<2)return 0;
        dir=e.cluster;
    }
    *out=dir;return 1;
}
static int find_free_entry(uint32_t dir,uint32_t *sector,uint16_t *offset){
    uint32_t c=dir;
    for(uint32_t chain=0;chain<clusters;++chain){
        uint32_t base=clsec(c);if(base==0xFFFFFFFFu)return 0;
        for(uint32_t s=0;s<spc;++s){
            if(!readrel(base+s,sec))return 0;
            for(unsigned o=0;o<SS;o+=32){
                if(sec[o]==0x00||sec[o]==0xE5){*sector=base+s;*offset=(uint16_t)o;return 1;}
            }
        }
        uint32_t nx=nextc(c);
        if(nx>=EOC||nx==BAD||nx<2)return 0;
        c=nx;
    }
    return 0;
}

/*
 * Save/create a file using an 8.3 destination name. New data is written to a
 * newly allocated chain before the directory entry is switched to it. The
 * previous chain is reclaimed only after the directory update succeeds.
 * A failed save can leave allocated-but-unreferenced clusters; it will not
 * deliberately free the old file's chain before the new entry is committed.
 */
void fs_set_write_progress_hook(fs_write_progress_fn hook){write_progress_hook=hook;}

int fs_write_file(const char *path,const uint8_t *input,uint32_t size){
    if(!mounted||!path||(!input&&size)||size>0xFFFFFFFFu-SS)return 0;
    while(*path=='/')++path;
    if(!*path)return 0;
    const char *last=path;
    for(const char *p=path;*p;++p)if(*p=='/')last=p+1;
    if(!*last)return 0;
    char parent[512];uint32_t plen=(uint32_t)(last-path);
    if(plen>=sizeof(parent))return 0;
    for(uint32_t i=0;i<plen;++i)parent[i]=path[i];
    parent[plen]=0;
    uint32_t dir=root;
    if(plen&&!resolve_dir(parent,&dir))return 0;
    uint8_t name[11];if(!shortname(last,name))return 0;

    struct ent old={0};
    int exists=lookup(dir,last,&old);
    uint32_t entry_sector=0;uint16_t entry_offset=0;
    if(exists){
        if(old.attr&(0x01u|0x02u|0x04u|0x08u|0x10u))return 0;
        entry_sector=old.entry_sector;entry_offset=old.entry_offset;
    }else if(!find_free_entry(dir,&entry_sector,&entry_offset))return 0;

    uint32_t cluster_bytes=spc*SS;
    if(!cluster_bytes)return 0;
    uint32_t needed=size?((size-1u)/cluster_bytes)+1u:0;
    if(needed>clusters)return 0;
    uint32_t new_first=0;
    if(!allocate_chain(needed,&new_first))return 0;
    if(size&&!write_file_data(new_first,input,size)){
        release_chain(new_first);return 0;
    }

    if(!readrel(entry_sector,sec)){release_chain(new_first);return 0;}
    uint8_t *e=sec+entry_offset;
    if(exists&&e[0]==0xE5){release_chain(new_first);return 0;}
    if(!exists){
        for(unsigned i=0;i<32;++i)e[i]=0;
        for(unsigned i=0;i<11;++i)e[i]=name[i];
        e[11]=0x20;
    }
    e[20]=(uint8_t)(new_first>>16);e[21]=(uint8_t)(new_first>>24);
    e[26]=(uint8_t)new_first;e[27]=(uint8_t)(new_first>>8);
    e[28]=(uint8_t)size;e[29]=(uint8_t)(size>>8);
    e[30]=(uint8_t)(size>>16);e[31]=(uint8_t)(size>>24);
    if(!writerel(entry_sector,sec)){release_chain(new_first);return 0;}

    if(exists&&old.cluster>=2)release_chain(old.cluster);
    return 1;
}


/* Create a directory with initialized FAT32 "." and ".." entries. */
int fs_make_dir(const char *path) {
    if (!mounted || !path) return 0;
    char clean[512]; unsigned length = 0;
    while (*path == '/') ++path;
    while (path[length]) { if (length >= sizeof(clean)-1) return 0; clean[length]=path[length]; ++length; }
    while (length && clean[length-1]=='/') --length;
    if (!length) return 0;
    clean[length]=0;
    char *last=clean;
    for (unsigned i=0;i<length;++i) if (clean[i]=='/') last=clean+i+1;
    if (!*last) return 0;
    uint32_t dir=root;
    if (last!=clean) {
        char saved=last[-1]; last[-1]=0;
        int ok=resolve_dir(clean,&dir); last[-1]=saved;
        if (!ok) return 0;
    }
    uint8_t name[11]; if (!shortname(last,name)) return 0;
    struct ent existing={0}; if (lookup(dir,last,&existing)) return 0;
    uint32_t entry_sector=0; uint16_t entry_offset=0;
    if (!find_free_entry(dir,&entry_sector,&entry_offset)) return 0;
    uint32_t cluster=0;
    if (!find_free_cluster(2,&cluster) || !fat_set(cluster,EOC)) return 0;
    uint32_t first=clsec(cluster);
    if (first==0xFFFFFFFFu) { release_chain(cluster); return 0; }
    for (uint32_t s=0;s<spc;++s) {
        for (unsigned i=0;i<SS;++i) sec[i]=0;
        if (s==0) {
            uint8_t *dot=sec; dot[0]='.'; dot[11]=0x10;
            dot[20]=(uint8_t)(cluster>>16); dot[21]=(uint8_t)(cluster>>24);
            dot[26]=(uint8_t)cluster; dot[27]=(uint8_t)(cluster>>8);
            uint8_t *dd=sec+32; dd[0]='.'; dd[1]='.'; dd[11]=0x10;
            dd[20]=(uint8_t)(dir>>16); dd[21]=(uint8_t)(dir>>24);
            dd[26]=(uint8_t)dir; dd[27]=(uint8_t)(dir>>8);
        }
        if (!writerel(first+s,sec)) { release_chain(cluster); return 0; }
    }
    if (!readrel(entry_sector,sec)) { release_chain(cluster); return 0; }
    uint8_t *e=sec+entry_offset;
    for (unsigned i=0;i<32;++i) e[i]=0;
    for (unsigned i=0;i<11;++i) e[i]=name[i];
    e[11]=0x10; e[20]=(uint8_t)(cluster>>16); e[21]=(uint8_t)(cluster>>24);
    e[26]=(uint8_t)cluster; e[27]=(uint8_t)(cluster>>8);
    if (!writerel(entry_sector,sec)) { release_chain(cluster); return 0; }
    return 1;
}


/*
 * Format the primary-master ATA disk as one MBR FAT32 partition.
 * The shell must require an explicit "format confirm" before calling this.
 * Only metadata and FAT sectors are initialized; user data sectors are not
 * bulk-zeroed. Formatting is destructive and is not power-failure atomic.
 */
static void put16(uint8_t *p,uint16_t v){p[0]=(uint8_t)v;p[1]=(uint8_t)(v>>8);}
static void put32(uint8_t *p,uint32_t v){p[0]=(uint8_t)v;p[1]=(uint8_t)(v>>8);p[2]=(uint8_t)(v>>16);p[3]=(uint8_t)(v>>24);}
static int format_write(uint32_t lba,const uint8_t *b){
    return lba<ata_sector_count() && lba<0x10000000u && ata_write_sector(lba,b);
}
int fs_format_fat32(void){
    mounted=0;
    msg="format not started";
    if(!ata_is_ready()){msg="primary-master ATA disk not detected";return 0;}
    uint32_t disk=ata_sector_count();
    if(disk<=4096u){msg="disk too small for FAT32 formatter";return 0;}
    if(disk>0x10000000u)disk=0x10000000u; /* ATA driver currently uses LBA28. */
    const uint32_t start=2048u;
    uint32_t total=disk-start;
    uint8_t chosen_spc=0;
    uint32_t chosen_fat=0,chosen_clusters=0;
    static const uint8_t cluster_sizes[]={1,2,4,8,16,32,64,128};
    for(unsigned k=0;k<sizeof(cluster_sizes);++k){
        uint32_t sp=cluster_sizes[k],fat=1,cl=0;
        for(unsigned pass=0;pass<16;++pass){
            uint64_t data_start=32ull+2ull*fat;
            if(data_start>=total)break;
            cl=(uint32_t)(((uint64_t)total-data_start)/sp);
            uint64_t need=((uint64_t)cl+2ull)*4ull;
            uint32_t next=(uint32_t)((need+SS-1u)/SS);
            if(next==fat)break;
            fat=next;
        }
        uint64_t data_start=32ull+2ull*fat;
        if(data_start>=total)continue;
        cl=(uint32_t)(((uint64_t)total-data_start)/sp);
        if(cl>=65525u && cl<=0x0FFFFFF5u && fat){
            chosen_spc=(uint8_t)sp;chosen_fat=fat;chosen_clusters=cl;break;
        }
    }
    if(!chosen_spc){msg="disk size is outside supported FAT32 range";return 0;}
    uint32_t data_start=32u+2u*chosen_fat;
    uint32_t volume_sectors=data_start+chosen_clusters*chosen_spc;
    if(volume_sectors>total)volume_sectors=total;
    if(!volume_sectors || start>disk-volume_sectors){msg="invalid FAT32 geometry";return 0;}

    /* Build the FAT32 volume boot record. */
    for(unsigned i=0;i<SS;++i)sec[i]=0;
    sec[0]=0xEB;sec[1]=0x58;sec[2]=0x90;
    const char oem[8]={'C','A','R','S','O','N','O','S'};
    for(unsigned i=0;i<8;++i)sec[3+i]=(uint8_t)oem[i];
    put16(sec+11,SS);sec[13]=chosen_spc;put16(sec+14,32);sec[16]=2;
    sec[21]=0xF8;put16(sec+24,63);put16(sec+26,255);
    put32(sec+28,start);put32(sec+32,volume_sectors);
    put32(sec+36,chosen_fat);put16(sec+40,0);put16(sec+42,0);
    put32(sec+44,2);put16(sec+48,1);put16(sec+50,6);
    sec[64]=0x80;sec[66]=0x29;put32(sec+67,0x43415253u);
    const char label[11]={'C','A','R','S','O','N','O','S',' ',' ',' '};
    for(unsigned i=0;i<11;++i)sec[71+i]=(uint8_t)label[i];
    const char fstype[8]={'F','A','T','3','2',' ',' ',' '};
    for(unsigned i=0;i<8;++i)sec[82+i]=(uint8_t)fstype[i];
    sec[510]=0x55;sec[511]=0xAA;
    if(!format_write(start,sec)){msg="failed writing FAT32 boot sector";return 0;}

    /* FAT32 FSInfo sector and its backup. */
    for(unsigned i=0;i<SS;++i)sec[i]=0;
    put32(sec,0x41615252u);put32(sec+484,0x61417272u);
    put32(sec+488,chosen_clusters-1u);put32(sec+492,3u);
    put32(sec+508,0xAA550000u);
    if(!format_write(start+1u,sec) || !format_write(start+7u,sec)){
        msg="failed writing FAT32 FSInfo";return 0;
    }
    if(!format_write(start+6u,(const uint8_t[SS]){
        [0]=0xEB,[1]=0x58,[2]=0x90,[3]='C',[4]='A',[5]='R',[6]='S',[7]='O',[8]='N',[9]='O',[10]='S',
        [11]=0x00,[12]=0x02,[13]=chosen_spc,[14]=0x20,[15]=0x00,[16]=0x02,
        [21]=0xF8,[24]=0x3F,[25]=0x00,[26]=0xFF,[27]=0x00,
        [28]=(uint8_t)start,[29]=(uint8_t)(start>>8),[30]=(uint8_t)(start>>16),[31]=(uint8_t)(start>>24),
        [32]=(uint8_t)volume_sectors,[33]=(uint8_t)(volume_sectors>>8),[34]=(uint8_t)(volume_sectors>>16),[35]=(uint8_t)(volume_sectors>>24),
        [36]=(uint8_t)chosen_fat,[37]=(uint8_t)(chosen_fat>>8),[38]=(uint8_t)(chosen_fat>>16),[39]=(uint8_t)(chosen_fat>>24),
        [44]=2,[48]=1,[50]=6,[64]=0x80,[66]=0x29,[67]=0x53,[68]=0x52,[69]=0x41,[70]=0x43,
        [71]='C',[72]='A',[73]='R',[74]='S',[75]='O',[76]='N',[77]='O',[78]='S',
        [82]='F',[83]='A',[84]='T',[85]='3',[86]='2',[510]=0x55,[511]=0xAA
    })){msg="failed writing backup boot sector";return 0;}

    /* Initialize both FAT copies, reserving entries 0, 1, and root cluster 2. */
    for(uint32_t f=0;f<2;++f){
        for(uint32_t s=0;s<chosen_fat;++s){
            for(unsigned i=0;i<SS;++i)sec[i]=0;
            if(s==0){put32(sec,0x0FFFFFF8u);put32(sec+4,0xFFFFFFFFu);put32(sec+8,0x0FFFFFFFu);}
            if(!format_write(start+32u+f*chosen_fat+s,sec)){
                msg="failed initializing FAT tables";return 0;
            }
        }
    }
    /* Initialize the root directory cluster. */
    uint32_t root_lba=start+data_start;
    for(uint32_t s=0;s<chosen_spc;++s){
        for(unsigned i=0;i<SS;++i)sec[i]=0;
        if(!format_write(root_lba+s,sec)){msg="failed initializing root directory";return 0;}
    }

    /* Publish a single MBR type-0C FAT32 LBA partition after metadata exists. */
    for(unsigned i=0;i<SS;++i)sec[i]=0;
    sec[446+1]=0xFF;sec[446+2]=0xFF;sec[446+3]=0xFF;sec[446+4]=0x0C;
    sec[446+5]=0xFF;sec[446+6]=0xFF;sec[446+7]=0xFF;
    put32(sec+446+8,start);put32(sec+446+12,volume_sectors);
    sec[510]=0x55;sec[511]=0xAA;
    if(!format_write(0,sec)){msg="failed writing MBR partition table";return 0;}
    msg="FAT32 format written; verifying mount";
    if(!fs_init()){msg="format completed but FAT32 verification failed";return 0;}
    msg="FAT32 formatted and mounted read-write";
    return 1;
}
