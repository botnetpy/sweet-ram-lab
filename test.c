/* Host checks. These do not run XNU or access hardware. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/types.h>
#include <sys/errno.h>
#include "ram_guard.h"

int sweet_ufs_rootdev(dev_t *);
int sweet_ufs_flush_final(void);
int sweet_ufs_part_size(const char *, uint8_t *, uint64_t *);
int sweet_ufs_read_part(const char *, uint64_t, void *, uint64_t);
void sweet_log_append(const char *, int);
uint32_t sweet_log_copy(uint64_t *, char *, uint32_t);
uint64_t sweet_log_position(void);
void sweet_log_sync(void);

#define CHECK(e) do { ++total; if (!(e)) { fprintf(stderr, "failure on line %d\n", __LINE__); return 1; } } while(0)
int main(void)
{
    unsigned total=0;
    char cmd[SWEET_LAB_XNU_BYTES]="rd=md0";
    CHECK(lab_xnu_cmd(cmd,sizeof(cmd)));
    CHECK(lab_loader_cmd(cmd,608));
#if defined(SWEET_XNU_8796)
    CHECK(!lab_xnu_cmd(cmd,1024));
#else
    CHECK(!lab_xnu_cmd(cmd,608));
#endif
    CHECK(!lab_loader_cmd(cmd,1024));
    CHECK(!lab_xnu_cmd(NULL,sizeof(cmd)));
    CHECK(!lab_loader_cmd(cmd,7));
    for (size_t i=0; i<sizeof(cmd); ++i) {
        cmd[i]^=1;
        CHECK(!lab_xnu_cmd(cmd,sizeof(cmd)));
        if (i<608) CHECK(!lab_loader_cmd(cmd,608));
        cmd[i]^=1;
    }
    const uint64_t lo=0x40000000, len=SWEET_LAB_DISK_BYTES;
    CHECK(lab_can_register(lo,len,16,lo,lo+len,-1,0));
    CHECK(!lab_can_register(lo,len,16,lo,lo+len,1,0));
    CHECK(!lab_can_register(lo,len,16,lo,lo+len,-1,1));
    CHECK(!lab_can_register(lo,len,8,lo,lo+len,-1,0));
    CHECK(!lab_can_register(lo,len-1,16,lo,lo+len,-1,0));
    CHECK(!lab_can_register(lo,len,16,lo+1,lo+len,-1,0));
    CHECK(!lab_can_register(lo+1,len,16,lo+1,lo+len+1,-1,0));
    CHECK(!lab_can_register(lo,len,16,lo,lo+len-1,-1,0));
    CHECK(!lab_can_register(UINT64_MAX-16383,len,16,UINT64_MAX-16383,len-16384,-1,0));
    const struct lab_md_result good={5,5,5,0,0,0,0x80000000,0x80000000,len};
    CHECK(lab_bound_md0(&good,"md0",4));
    CHECK(!lab_bound_md0(&good,"md00",5));
    CHECK(!lab_bound_md0(&good,"sd0a",5));
    CHECK(!lab_bound_md0(&good,"md0",3));
    CHECK(!lab_bound_md0(NULL,"md0",4));
#define BAD(member,value) do { struct lab_md_result altered=good; altered.member=(value); CHECK(!lab_bound_md0(&altered,"md0",4)); } while(0)
    BAD(lookup_error,6); BAD(range_error,5); BAD(root_flags,1); BAD(added_dev,-1);
    BAD(lookup_dev,2); BAD(selected_dev,2); BAD(expected_va,lo); BAD(actual_va,lo);
    BAD(actual_len,0);
    CHECK(lab_mount_passed(0,1)); CHECK(!lab_mount_passed(1,1)); CHECK(!lab_mount_passed(0,2));
    dev_t device=42;
    uint8_t lun=16;
    uint64_t out=99;
    char buf[]="sentinel";
    CHECK(sweet_ufs_rootdev(&device)==ENXIO && device==42);
    CHECK(sweet_ufs_flush_final()==ENXIO);
    CHECK(sweet_ufs_part_size("x",&lun,&out)==ENXIO && lun==16 && out==99);
    CHECK(sweet_ufs_read_part("x",UINT64_MAX,buf,sizeof(buf))==ENXIO);
    sweet_log_append(buf,8);
    CHECK(sweet_log_copy(&out,buf,8)==0 && out==99);
    CHECK(sweet_log_position()==0);
    sweet_log_sync();
    CHECK(!strcmp(buf,"sentinel"));
    printf("Host assertions passed: %u\n",total);
    return 0;
}
