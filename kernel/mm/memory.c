#include <stdint.h>
#include "../include/memory.h"

struct limine_memmap_entry { uint64_t base, length, type; };
struct limine_memmap_response { uint64_t revision, entry_count; struct limine_memmap_entry **entries; };
struct limine_memmap_request { uint64_t id[4], revision; struct limine_memmap_response *response; };
struct limine_hhdm_response { uint64_t revision, offset; };
struct limine_hhdm_request { uint64_t id[4], revision; struct limine_hhdm_response *response; };

__attribute__((used, section(".limine_requests"), aligned(8)))
static volatile struct limine_memmap_request memmap_request = {
 .id={0xc7b1dd30df4c8b88,0x0a82e883a194f07b,0x67cf3d9d378a806f,0xe304acdfc50c3c62},.revision=0,.response=0
};
__attribute__((used, section(".limine_requests"), aligned(8)))
static volatile struct limine_hhdm_request hhdm_request = {
 .id={0xc7b1dd30df4c8b88,0x0a82e883a194f07b,0x48dcf1cb8ad2b852,0x63984e959a98244b},.revision=0,.response=0
};

static uint64_t usable_bytes, region_count, hhdm_offset;
#define MMIO_WINDOW 0xFFFFFF0000000000ull
#define PAGE_SIZE 4096ull
#define HUGE_SIZE 0x200000ull
#define MMIO_PML4_INDEX 510u
#define COM1 0x3F8
static uint8_t mmio_inb(uint16_t port)
{
 uint8_t value;
 __asm__ volatile("inb %1,%0":"=a"(value):"Nd"(port));
 return value;
}
static void mmio_outb(uint16_t port,uint8_t value)
{
 __asm__ volatile("outb %0,%1"::"a"(value),"Nd"(port));
}
static void mmio_log(const char *s)
{
 while (*s) {
  while ((mmio_inb(COM1+5)&0x20u)==0) __asm__ volatile("pause");
  mmio_outb(COM1,(uint8_t)*s++);
 }
}
static void mmio_log_hex(uint64_t v)
{
 static const char h[]="0123456789ABCDEF";
 mmio_log("0x");
 for(int n=60;n>=0;n-=4) {
  while ((mmio_inb(COM1+5)&0x20u)==0) __asm__ volatile("pause");
  mmio_outb(COM1,(uint8_t)h[(v>>n)&15u]);
 }
 mmio_log("\n");
}
static uint64_t mmio_pdpt[512] __attribute__((aligned(4096)));
static uint64_t mmio_pd[512] __attribute__((aligned(4096)));
static uint64_t mapped_mmio_base;
static int mmio_mapped;

static uint64_t kernel_phys(const void *pointer)
{
 const uint64_t v=(uint64_t)(uintptr_t)pointer;
 if(v<0xFFFFFFFF80000000ull) return UINT64_MAX;
 const uint64_t p=0x00100000ull+(v-0xFFFFFFFF80000000ull);
 return p<0x100000000ull?p:UINT64_MAX;
}

void memory_init(void)
{
 usable_bytes=0; region_count=0; hhdm_offset=0;
 struct limine_memmap_response *r=memmap_request.response;
 if(r&&r->entries) for(uint64_t i=0;i<r->entry_count;++i){
  struct limine_memmap_entry *e=r->entries[i]; if(!e) continue;
  if(e->type==0){if(UINT64_MAX-usable_bytes>=e->length)usable_bytes+=e->length;++region_count;}
 }
 struct limine_hhdm_response *h=hhdm_request.response;
 if(h)hhdm_offset=h->offset;
}
uint64_t memory_usable_bytes(void){return usable_bytes;}
uint64_t memory_region_count(void){return region_count;}
uint64_t memory_hhdm_offset(void){return hhdm_offset;}

/*
 * Install one 2 MiB uncached identity-physical mapping in an otherwise-unused
 * PML4 slot. The dedicated virtual window is intentionally isolated from the
 * kernel image and Limine HHDM. Refuse to overwrite any existing mapping.
 */
void *memory_map_mmio(uint64_t physical, uint64_t length)
{
 mmio_log("MMIO map: enter, physical="); mmio_log_hex(physical);
 mmio_log("MMIO map: HHDM="); mmio_log_hex(hhdm_offset);
 if(!hhdm_offset||!length||physical>0xFFFFFFFFull) {mmio_log("MMIO map: rejected arguments\n");return 0;}
 uint64_t base=physical&~(HUGE_SIZE-1);
 uint64_t offset=physical-base;
 if(length>HUGE_SIZE-offset) {mmio_log("MMIO map: range exceeds 2MiB window\n");return 0;}
 if(mmio_mapped) {
  mmio_log("MMIO map: existing mapping base=");mmio_log_hex(mapped_mmio_base);
  return mapped_mmio_base==base?(void *)(uintptr_t)(MMIO_WINDOW+offset):0;
 }
 uint64_t cr3; __asm__ volatile("mov %%cr3,%0":"=r"(cr3));
 uint64_t pml4_phys=cr3&0x000FFFFFFFFFF000ull;
 mmio_log("MMIO map: CR3=");mmio_log_hex(cr3);
 mmio_log("MMIO map: PML4 physical=");mmio_log_hex(pml4_phys);
 if(pml4_phys>UINT64_MAX-hhdm_offset) {mmio_log("MMIO map: PML4 HHDM overflow\n");return 0;}
 volatile uint64_t *pml4=(volatile uint64_t *)(uintptr_t)(hhdm_offset+pml4_phys);
 mmio_log("MMIO map: PML4 virtual=");mmio_log_hex((uint64_t)(uintptr_t)pml4);
 uint64_t pml4_entry=pml4[MMIO_PML4_INDEX];
 mmio_log("MMIO map: target PML4 entry=");mmio_log_hex(pml4_entry);
 if(pml4_entry&1u) {mmio_log("MMIO map: target PML4 slot already occupied\n");return 0;}
 uint64_t pdpt_phys=kernel_phys(mmio_pdpt),pd_phys=kernel_phys(mmio_pd);
 mmio_log("MMIO map: PDPT physical=");mmio_log_hex(pdpt_phys);
 mmio_log("MMIO map: PD physical=");mmio_log_hex(pd_phys);
 if(pdpt_phys==UINT64_MAX||pd_phys==UINT64_MAX||(pdpt_phys&4095u)||(pd_phys&4095u)) {mmio_log("MMIO map: page-table physical address invalid\n");return 0;}
 for(unsigned i=0;i<512;++i){mmio_pdpt[i]=0;mmio_pd[i]=0;}
 mmio_pdpt[0]=pd_phys|0x003u;
 mmio_pd[0]=base|0x09Bu;
 __asm__ volatile("mfence":::"memory");
 mmio_log("MMIO map: installing PML4 entry\n");
 pml4[MMIO_PML4_INDEX]=pdpt_phys|0x003u;
 __asm__ volatile("mfence":::"memory");
 uint64_t installed=pml4[MMIO_PML4_INDEX];
 mmio_log("MMIO map: PML4 readback=");mmio_log_hex(installed);
 if((installed&0x000FFFFFFFFFF000ull)!=pdpt_phys || !(installed&1u)) {
  mmio_log("MMIO map: PML4 readback verification failed\n");
  pml4[MMIO_PML4_INDEX]=0;
  __asm__ volatile("mfence":::"memory");
  return 0;
 }
 mmio_log("MMIO map: reloading CR3\n");
 __asm__ volatile("mov %%cr3,%%rax; mov %%rax,%%cr3":::"rax","memory");
 mapped_mmio_base=base; mmio_mapped=1;
 mmio_log("MMIO map: mapping installed, virtual=");mmio_log_hex(MMIO_WINDOW+offset);
 return (void *)(uintptr_t)(MMIO_WINDOW+offset);
}
