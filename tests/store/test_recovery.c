#include "sim_fs.h"
#include "bootstrap.h"
#include "journal_writer.h"
#include "recovery.h"
#include "canban/journal.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdio.h>
#include <string.h>
static const char *valid_payload="{\"changes\":[{\"type\":\"board\",\"action\":\"put\",\"board_id\":\"0123456789abcdef0123456789abcdef\",\"image\":{\"id\":\"0123456789abcdef0123456789abcdef\",\"prefix\":\"CB\",\"name\":\"Board\",\"description\":\"\",\"revision\":1,\"next_card_number\":1,\"columns\":[{\"id\":\"0123456789abcdef0123456789abcdee\",\"name\":\"Backlog\"}],\"labels\":[]}}]}";
static cb_fs_status random_id(void *ctx,unsigned char *out,size_t n)
{ (void)ctx; memset(out,1,n); return CB_FS_OK; }
static cb_reader_status visit(void *ctx,uint64_t seq,const void *payload,size_t n)
{ unsigned *count=ctx; ++*count; assert(seq==*count && n==strlen(valid_payload) && !memcmp(payload,valid_payload,n)); return CB_READER_OK; }
static cb_reader_status visit_second(void *ctx,uint64_t seq,const void *payload,size_t n)
{ unsigned *count=ctx; ++*count; assert(seq==2 && n==strlen(valid_payload) && !memcmp(payload,valid_payload,n)); return CB_READER_OK; }
static void assert_durable_size(cb_fs *fs,const char *path,size_t expected)
{
    cb_fs_handle h; unsigned char bytes[4096]; size_t n;
    assert(expected<sizeof(bytes));
    assert(fs->open(fs->ctx,path,CB_FS_READ,&h)==CB_FS_OK);
    assert(fs->read(fs->ctx,h,bytes,sizeof(bytes),&n)==CB_FS_OK && n==expected);
    assert(fs->close(fs->ctx,h)==CB_FS_OK);
}
static void sequence_case(uint64_t second,int valid)
{
    cb_sim_fs *sim=cb_sim_fs_create(); assert(sim); cb_fs *fs=cb_sim_fs_interface(sim);
    cb_fs_handle lock,h; size_t n,written; unsigned char frame[2048],before[4096],after[4096];
    assert(cb_bootstrap_create(fs,random_id,NULL,&lock)==CB_FS_OK);
    assert(fs->open(fs->ctx,"journal/000000000001.log",CB_FS_READ_WRITE,&h)==CB_FS_OK);
    assert(fs->seek(fs->ctx,h,CB_JOURNAL_HEADER_SIZE)==CB_FS_OK);
    assert(cb_journal_record_encode(frame,sizeof(frame),1,valid_payload,strlen(valid_payload),&written)==CB_JOURNAL_OK);
    assert(fs->write(fs->ctx,h,frame,written,&n)==CB_FS_OK && n==written);
    assert(cb_journal_record_encode(frame,sizeof(frame),second,valid_payload,strlen(valid_payload),&written)==CB_JOURNAL_OK);
    assert(fs->write(fs->ctx,h,frame,written,&n)==CB_FS_OK && n==written);
    assert(fs->flush(fs->ctx,h)==CB_FS_OK && fs->seek(fs->ctx,h,0)==CB_FS_OK);
    size_t original; assert(fs->read(fs->ctx,h,before,sizeof(before),&original)==CB_FS_OK);
    assert(fs->close(fs->ctx,h)==CB_FS_OK);
    cb_recovery_result result; unsigned count=0;
    cb_reader_status status=cb_recover_journal(fs,1,visit_second,&count,&result);
    if (valid) assert(status==CB_READER_OK && count==1 && result.last_sequence==2);
    else assert(status==CB_READER_CORRUPT);
    assert(fs->open(fs->ctx,"journal/000000000001.log",CB_FS_READ,&h)==CB_FS_OK);
    assert(fs->read(fs->ctx,h,after,sizeof(after),&n)==CB_FS_OK && n==original && !memcmp(before,after,n));
    assert(fs->close(fs->ctx,h)==CB_FS_OK);
    if (valid) {
        /* A malformed first record header with a valid later frame is
         * corruption, not an invitation to scan forward and resume. */
        assert(fs->open(fs->ctx,"journal/000000000001.log",CB_FS_READ_WRITE,&h)==CB_FS_OK);
        assert(fs->seek(fs->ctx,h,CB_JOURNAL_HEADER_SIZE)==CB_FS_OK);
        assert(fs->write(fs->ctx,h,"X",1,&n)==CB_FS_OK && n==1);
        assert(fs->flush(fs->ctx,h)==CB_FS_OK && fs->close(fs->ctx,h)==CB_FS_OK);
        before[CB_JOURNAL_HEADER_SIZE]='X'; count=0;
        assert(cb_recover_journal(fs,1,visit_second,&count,&result)==CB_READER_CORRUPT && count==0);
        assert(fs->open(fs->ctx,"journal/000000000001.log",CB_FS_READ,&h)==CB_FS_OK);
        assert(fs->read(fs->ctx,h,after,sizeof(after),&n)==CB_FS_OK && n==original && !memcmp(before,after,n));
        assert(fs->close(fs->ctx,h)==CB_FS_OK);
    }
    cb_sim_fs_destroy(sim);
}
static void torn_resume(void)
{
    cb_sim_fs *sim=cb_sim_fs_create(); assert(sim); cb_fs *fs=cb_sim_fs_interface(sim);
    cb_fs_handle lock,h; uint64_t seq; cb_journal_writer writer;
    assert(cb_bootstrap_create(fs,random_id,NULL,&lock)==CB_FS_OK);
    assert(fs->open(fs->ctx,"journal/000000000001.log",CB_FS_READ_WRITE,&h)==CB_FS_OK);
    assert(fs->seek(fs->ctx,h,CB_JOURNAL_HEADER_SIZE)==CB_FS_OK);
    assert(cb_writer_init(&writer,fs,h,1,0,CB_JOURNAL_HEADER_SIZE)==CB_WRITER_OK);
    assert(cb_writer_append(&writer,valid_payload,strlen(valid_payload),&seq)==CB_WRITER_OK && seq==1);
    assert(cb_writer_append(&writer,valid_payload,strlen(valid_payload),&seq)==CB_WRITER_OK && seq==2);
    uint64_t torn_size=writer.size-3;
    assert(cb_writer_close(&writer)==CB_WRITER_OK);
    assert(fs->open(fs->ctx,"journal/000000000001.log",CB_FS_READ_WRITE,&h)==CB_FS_OK);
    assert(fs->truncate(fs->ctx,h,torn_size)==CB_FS_OK && fs->flush(fs->ctx,h)==CB_FS_OK);
    assert(fs->close(fs->ctx,h)==CB_FS_OK);
    cb_recovery_result result; unsigned count=0;
    assert(cb_recover_journal(fs,0,visit,&count,&result)==CB_READER_OK && count==1 && result.last_sequence==1);
    size_t repaired_size=(size_t)result.active_size;
    cb_sim_fs_crash(sim);
    assert_durable_size(fs,"journal/000000000001.log",repaired_size);
    assert(fs->open(fs->ctx,"journal/000000000001.log",CB_FS_READ_WRITE,&h)==CB_FS_OK);
    assert(fs->seek(fs->ctx,h,result.active_size)==CB_FS_OK);
    assert(cb_writer_init(&writer,fs,h,result.active_segment,result.last_sequence,result.active_size)==CB_WRITER_OK);
    assert(cb_writer_append(&writer,valid_payload,strlen(valid_payload),&seq)==CB_WRITER_OK && seq==2);
    assert(cb_writer_close(&writer)==CB_WRITER_OK); cb_sim_fs_crash(sim); count=0;
    assert(cb_recover_journal(fs,0,visit,&count,&result)==CB_READER_OK && count==2 && result.last_sequence==2);
    cb_sim_fs_destroy(sim);
}
static void partial_persistence(void)
{
    unsigned char frame[2048]; size_t written;
    assert(cb_journal_record_encode(frame,sizeof(frame),1,valid_payload,strlen(valid_payload),&written)==CB_JOURNAL_OK);
    const size_t cuts[]={0,1,15,16,written-1,written};
    for (size_t i=0;i<sizeof(cuts)/sizeof(*cuts);++i) {
        cb_sim_fs *sim=cb_sim_fs_create(); assert(sim); cb_fs *fs=cb_sim_fs_interface(sim);
        cb_fs_handle lock,h; size_t n;
        assert(cb_bootstrap_create(fs,random_id,NULL,&lock)==CB_FS_OK);
        const char *path="journal/000000000001.log";
        assert(fs->open(fs->ctx,path,CB_FS_READ_WRITE,&h)==CB_FS_OK);
        assert(fs->seek(fs->ctx,h,CB_JOURNAL_HEADER_SIZE)==CB_FS_OK);
        assert(fs->write(fs->ctx,h,frame,written,&n)==CB_FS_OK && n==written);
        assert(cb_sim_fs_persist_prefix(sim,path,CB_JOURNAL_HEADER_SIZE+cuts[i])==CB_FS_OK);
        cb_sim_fs_crash(sim); cb_recovery_result result; unsigned count=0;
        assert(cb_recover_journal(fs,0,visit,&count,&result)==CB_READER_OK);
        assert(count==(cuts[i]==written?1u:0u) && result.last_sequence==count);
        size_t repaired_size=(size_t)result.active_size;
        cb_sim_fs_crash(sim); count=0;
        assert_durable_size(fs,path,repaired_size);
        assert(cb_recover_journal(fs,0,visit,&count,&result)==CB_READER_OK);
        assert(count==(cuts[i]==written?1u:0u)); cb_sim_fs_destroy(sim);
    }
}
typedef struct chain_visitor { char payloads[3][512]; unsigned count; } chain_visitor;
static cb_reader_status visit_chain(void *ctx,uint64_t seq,const void *payload,size_t n)
{
    chain_visitor *v=ctx; assert(seq>=1 && seq<=3 && seq==++v->count);
    assert(n==strlen(v->payloads[seq-1]) && !memcmp(payload,v->payloads[seq-1],n));
    return CB_READER_OK;
}
/* Externally deleting synchronized data is not a simulated power failure.
 * A removed suffix is indistinguishable, while later segment evidence must
 * make a missing middle segment or earlier damaged header fail closed. */
static void contiguous_chain(int scenario)
{
    cb_sim_fs *sim=cb_sim_fs_create(); assert(sim); cb_fs *fs=cb_sim_fs_interface(sim);
    cb_fs_handle lock,h; size_t n,written; unsigned char header[CB_JOURNAL_HEADER_SIZE],frame[2048],before[2048],after[2048];
    chain_visitor v={0}; const char *names[]={"First","Other","Third"};
    assert(strlen(valid_payload)<sizeof(v.payloads[0]));
    for (size_t i=0;i<3;++i) {
        memcpy(v.payloads[i],valid_payload,strlen(valid_payload)+1); char *name=strstr(v.payloads[i],"Board"); assert(name); memcpy(name,names[i],5);
    }
    assert(cb_bootstrap_create(fs,random_id,NULL,&lock)==CB_FS_OK);
    for (unsigned i=1;i<=3;++i) {
        char path[40]; (void)snprintf(path,sizeof(path),"journal/%012u.log",i);
        assert(fs->open(fs->ctx,path,i==1?CB_FS_READ_WRITE:CB_FS_CREATE_EXCLUSIVE,&h)==CB_FS_OK);
        if (i==1) assert(fs->seek(fs->ctx,h,CB_JOURNAL_HEADER_SIZE)==CB_FS_OK);
        else {
            assert(cb_journal_header_encode(header,i,i)==CB_JOURNAL_OK);
            assert(fs->write(fs->ctx,h,header,sizeof(header),&n)==CB_FS_OK && n==sizeof(header));
        }
        assert(cb_journal_record_encode(frame,sizeof(frame),i,v.payloads[i-1],strlen(v.payloads[i-1]),&written)==CB_JOURNAL_OK);
        assert(fs->write(fs->ctx,h,frame,written,&n)==CB_FS_OK && n==written);
        assert(fs->flush(fs->ctx,h)==CB_FS_OK && fs->close(fs->ctx,h)==CB_FS_OK);
    }
    assert(fs->sync_dir(fs->ctx,"journal")==CB_FS_OK); cb_sim_fs_crash(sim);
    cb_recovery_result result; assert(cb_recover_journal(fs,0,visit_chain,&v,&result)==CB_READER_OK && v.count==3 && result.last_sequence==3);
    const char *evidence=scenario==2?"journal/000000000001.log":"journal/000000000003.log";
    if (scenario==2) {
        assert(fs->open(fs->ctx,evidence,CB_FS_READ_WRITE,&h)==CB_FS_OK);
        assert(fs->write(fs->ctx,h,"X",1,&n)==CB_FS_OK && n==1);
        assert(fs->flush(fs->ctx,h)==CB_FS_OK && fs->close(fs->ctx,h)==CB_FS_OK);
    } else {
        assert(fs->unlink(fs->ctx,scenario==0?"journal/000000000003.log":"journal/000000000002.log")==CB_FS_OK);
        assert(fs->sync_dir(fs->ctx,"journal")==CB_FS_OK);
    }
    assert(fs->open(fs->ctx,evidence,CB_FS_READ,&h)==(scenario==0?CB_FS_NOT_FOUND:CB_FS_OK));
    size_t original=0;
    if (scenario) { assert(fs->read(fs->ctx,h,before,sizeof(before),&original)==CB_FS_OK); assert(fs->close(fs->ctx,h)==CB_FS_OK); }
    v.count=0;
    if (scenario) {
        assert(cb_recover_journal(fs,0,visit_chain,&v,&result)==CB_READER_CORRUPT);
        assert(fs->open(fs->ctx,evidence,CB_FS_READ,&h)==CB_FS_OK);
        assert(fs->read(fs->ctx,h,after,sizeof(after),&n)==CB_FS_OK && n==original && !memcmp(before,after,n));
        assert(fs->close(fs->ctx,h)==CB_FS_OK);
    } else {
        assert(cb_recover_journal(fs,0,visit_chain,&v,&result)==CB_READER_OK && v.count==2 && result.last_sequence==2);
        assert(fs->open(fs->ctx,"journal/000000000002.log",CB_FS_READ_WRITE,&h)==CB_FS_OK);
        assert(fs->seek(fs->ctx,h,result.active_size)==CB_FS_OK);
        cb_journal_writer writer; uint64_t seq;
        assert(cb_writer_init(&writer,fs,h,result.active_segment,result.last_sequence,result.active_size)==CB_WRITER_OK);
        assert(cb_writer_append(&writer,v.payloads[2],strlen(v.payloads[2]),&seq)==CB_WRITER_OK && seq==3);
        assert(cb_writer_close(&writer)==CB_WRITER_OK); cb_sim_fs_crash(sim); v.count=0;
        assert(cb_recover_journal(fs,0,visit_chain,&v,&result)==CB_READER_OK && v.count==3 && result.last_sequence==3);
    }
    cb_sim_fs_destroy(sim);
}
int main(void)
{
    sequence_case(2,1); sequence_case(1,0); sequence_case(3,0); torn_resume(); partial_persistence();
    contiguous_chain(0); contiguous_chain(1); contiguous_chain(2);
    cb_sim_fs *sim=cb_sim_fs_create(); assert(sim); cb_fs *fs=cb_sim_fs_interface(sim);
    cb_fs_handle lock,h; size_t n; uint64_t sequence;
    assert(cb_bootstrap_create(fs,random_id,NULL,&lock)==CB_FS_OK);
    assert(fs->open(fs->ctx,"journal/000000000001.log",CB_FS_READ_WRITE,&h)==CB_FS_OK);
    assert(fs->seek(fs->ctx,h,CB_JOURNAL_HEADER_SIZE)==CB_FS_OK);
    cb_journal_writer writer; assert(cb_writer_init(&writer,fs,h,1,0,CB_JOURNAL_HEADER_SIZE)==CB_WRITER_OK);
    assert(cb_writer_append(&writer,valid_payload,strlen(valid_payload),&sequence)==CB_WRITER_OK && sequence==1);
    assert(cb_writer_append(&writer,valid_payload,strlen(valid_payload),&sequence)==CB_WRITER_OK && sequence==2);
    assert(cb_writer_close(&writer)==CB_WRITER_OK);
    cb_sim_fs_crash(sim); cb_recovery_result result; unsigned count=0;
    assert(cb_recover_journal(fs,0,visit,&count,&result)==CB_READER_OK && count==2 && result.last_sequence==2);
    /* A corrupted length reaching exactly EOF must not conceal frame 2. */
    unsigned char before[2048],after[2048],length[4]; size_t original_size=(size_t)result.active_size, got;
    assert(original_size<=sizeof(before));
    assert(fs->open(fs->ctx,"journal/000000000001.log",CB_FS_READ_WRITE,&h)==CB_FS_OK);
    assert(fs->read(fs->ctx,h,before,original_size,&got)==CB_FS_OK && got==original_size);
    size_t damaged_length=original_size-CB_JOURNAL_HEADER_SIZE-CB_JOURNAL_RECORD_OVERHEAD;
    for (unsigned i=0;i<4;++i) length[i]=(unsigned char)(damaged_length>>(8u*i));
    memcpy(before+CB_JOURNAL_HEADER_SIZE+4,length,4);
    assert(fs->seek(fs->ctx,h,CB_JOURNAL_HEADER_SIZE+4)==CB_FS_OK);
    assert(fs->write(fs->ctx,h,length,4,&n)==CB_FS_OK && n==4);
    assert(fs->close(fs->ctx,h)==CB_FS_OK);
    count=0; assert(cb_recover_journal(fs,0,visit,&count,&result)==CB_READER_CORRUPT);
    assert(fs->open(fs->ctx,"journal/000000000001.log",CB_FS_READ_WRITE,&h)==CB_FS_OK);
    assert(fs->read(fs->ctx,h,after,sizeof(after),&got)==CB_FS_OK && got==original_size && !memcmp(before,after,got));
    size_t valid_length=strlen(valid_payload);
    for (unsigned i=0;i<4;++i) length[i]=(unsigned char)(valid_length>>(8u*i));
    assert(fs->seek(fs->ctx,h,CB_JOURNAL_HEADER_SIZE+4)==CB_FS_OK);
    assert(fs->write(fs->ctx,h,length,4,&n)==CB_FS_OK && n==4);
    assert(fs->flush(fs->ctx,h)==CB_FS_OK && fs->close(fs->ctx,h)==CB_FS_OK);
    count=0; assert(cb_recover_journal(fs,0,visit,&count,&result)==CB_READER_OK && count==2);
    /* A final-looking checksum fault is not recoverable in a sealed segment. */
    unsigned char sealed_header[CB_JOURNAL_HEADER_SIZE];
    assert(cb_journal_header_encode(sealed_header,2,3)==CB_JOURNAL_OK);
    assert(fs->open(fs->ctx,"journal/000000000002.log",CB_FS_CREATE_EXCLUSIVE,&h)==CB_FS_OK);
    assert(fs->write(fs->ctx,h,sealed_header,sizeof(sealed_header),&n)==CB_FS_OK && n==sizeof(sealed_header));
    assert(fs->close(fs->ctx,h)==CB_FS_OK);
    assert(fs->open(fs->ctx,"journal/000000000001.log",CB_FS_READ_WRITE,&h)==CB_FS_OK);
    assert(fs->seek(fs->ctx,h,original_size-1)==CB_FS_OK);
    unsigned char damaged=(unsigned char)(after[original_size-1]^1u);
    assert(fs->write(fs->ctx,h,&damaged,1,&n)==CB_FS_OK && n==1);
    assert(fs->close(fs->ctx,h)==CB_FS_OK);
    count=0; assert(cb_recover_journal(fs,0,visit,&count,&result)==CB_READER_CORRUPT);
    assert(fs->open(fs->ctx,"journal/000000000001.log",CB_FS_READ_WRITE,&h)==CB_FS_OK);
    assert(fs->seek(fs->ctx,h,original_size-1)==CB_FS_OK);
    assert(fs->read(fs->ctx,h,length,1,&got)==CB_FS_OK && got==1 && length[0]==damaged);
    assert(fs->seek(fs->ctx,h,original_size-1)==CB_FS_OK);
    assert(fs->write(fs->ctx,h,after+original_size-1,1,&n)==CB_FS_OK && n==1);
    assert(fs->flush(fs->ctx,h)==CB_FS_OK && fs->close(fs->ctx,h)==CB_FS_OK);
    assert(fs->unlink(fs->ctx,"journal/000000000002.log")==CB_FS_OK);
    /* A damaged length must not hide a complete later record. */
    assert(fs->open(fs->ctx,"journal/000000000001.log",CB_FS_READ_WRITE,&h)==CB_FS_OK);
    assert(fs->seek(fs->ctx,h,CB_JOURNAL_HEADER_SIZE+5)==CB_FS_OK);
    unsigned char bad=200;
    assert(fs->write(fs->ctx,h,&bad,1,&n)==CB_FS_OK && n==1);
    assert(fs->flush(fs->ctx,h)==CB_FS_OK && fs->close(fs->ctx,h)==CB_FS_OK);
    count=0; assert(cb_recover_journal(fs,0,visit,&count,&result)==CB_READER_CORRUPT);
    assert(fs->open(fs->ctx,"journal/000000000001.log",CB_FS_READ_WRITE,&h)==CB_FS_OK);
    assert(fs->seek(fs->ctx,h,CB_JOURNAL_HEADER_SIZE+5)==CB_FS_OK);
    unsigned char good=(unsigned char)(strlen(valid_payload)>>8);
    assert(fs->write(fs->ctx,h,&good,1,&n)==CB_FS_OK && n==1);
    assert(fs->flush(fs->ctx,h)==CB_FS_OK && fs->close(fs->ctx,h)==CB_FS_OK);
    count=0; assert(cb_recover_journal(fs,0,visit,&count,&result)==CB_READER_OK && count==2);
    /* Corruption of the complete final checksum is a recoverable torn tail. */
    assert(fs->open(fs->ctx,"journal/000000000001.log",CB_FS_READ_WRITE,&h)==CB_FS_OK);
    assert(fs->seek(fs->ctx,h,result.active_size-1)==CB_FS_OK);
    assert(fs->write(fs->ctx,h,"x",1,&n)==CB_FS_OK && n==1);
    assert(fs->flush(fs->ctx,h)==CB_FS_OK && fs->close(fs->ctx,h)==CB_FS_OK);
    assert(fs->open(fs->ctx,"journal/000000000001.log",CB_FS_READ,&h)==CB_FS_OK);
    assert(fs->read(fs->ctx,h,before,sizeof(before),&original_size)==CB_FS_OK);
    assert(fs->close(fs->ctx,h)==CB_FS_OK);
    count=0; assert(cb_recover_journal(fs,2,visit,&count,&result)==CB_READER_CORRUPT);
    assert(fs->open(fs->ctx,"journal/000000000001.log",CB_FS_READ,&h)==CB_FS_OK);
    assert(fs->read(fs->ctx,h,after,sizeof(after),&got)==CB_FS_OK && got==original_size && !memcmp(before,after,got));
    assert(fs->close(fs->ctx,h)==CB_FS_OK);
    count=0; assert(cb_recover_journal(fs,0,visit,&count,&result)==CB_READER_OK && count==1 && result.last_sequence==1);
    size_t repaired_size=(size_t)result.active_size;
    cb_sim_fs_crash(sim); count=0;
    assert_durable_size(fs,"journal/000000000001.log",repaired_size);
    assert(cb_recover_journal(fs,0,visit,&count,&result)==CB_READER_OK && count==1);
    /* A checkpoint beyond the preceding segment forbids deleting a torn header. */
    assert(fs->open(fs->ctx,"journal/000000000002.log",CB_FS_CREATE_EXCLUSIVE,&h)==CB_FS_OK);
    assert(fs->write(fs->ctx,h,"CBJ",3,&n)==CB_FS_OK && n==3);
    assert(fs->flush(fs->ctx,h)==CB_FS_OK && fs->close(fs->ctx,h)==CB_FS_OK);
    assert(fs->sync_dir(fs->ctx,"journal")==CB_FS_OK);
    cb_sim_fs_crash(sim);
    count=0; assert(cb_recover_journal(fs,2,visit,&count,&result)==CB_READER_CORRUPT);
    assert(fs->open(fs->ctx,"journal/000000000002.log",CB_FS_READ,&h)==CB_FS_OK);
    assert(fs->read(fs->ctx,h,after,sizeof(after),&got)==CB_FS_OK && got==3 && !memcmp(after,"CBJ",3));
    assert(fs->close(fs->ctx,h)==CB_FS_OK);
    count=0; assert(cb_recover_journal(fs,1,visit,&count,&result)==CB_READER_OK && result.last_sequence==1);
    assert(result.active_segment==1 && !result.reclaim_pending);
    assert(fs->open(fs->ctx,"journal/000000000002.log",CB_FS_READ,&h)==CB_FS_NOT_FOUND);
    cb_sim_fs_crash(sim);
    assert(fs->open(fs->ctx,"journal/000000000002.log",CB_FS_READ,&h)==CB_FS_NOT_FOUND);
    /* A surviving later segment proves the absence of the intermediate one. */
    assert(fs->open(fs->ctx,"journal/000000000003.log",CB_FS_CREATE_EXCLUSIVE,&h)==CB_FS_OK);
    unsigned char header[CB_JOURNAL_HEADER_SIZE]; assert(cb_journal_header_encode(header,3,3)==CB_JOURNAL_OK);
    assert(fs->write(fs->ctx,h,header,sizeof(header),&n)==CB_FS_OK && n==sizeof(header));
    assert(fs->flush(fs->ctx,h)==CB_FS_OK && fs->close(fs->ctx,h)==CB_FS_OK);
    assert(fs->sync_dir(fs->ctx,"journal")==CB_FS_OK);
    count=0; assert(cb_recover_journal(fs,0,visit,&count,&result)==CB_READER_CORRUPT);
    /* A checkpoint beyond the newest surviving record is observable. */
    count=0; assert(cb_recover_journal(fs,3,visit,&count,&result)==CB_READER_CORRUPT);
    /* A whole absent suffix leaves no observable gap and is outside the model. */
    assert(fs->unlink(fs->ctx,"journal/000000000003.log")==CB_FS_OK);
    assert(fs->sync_dir(fs->ctx,"journal")==CB_FS_OK); count=0;
    assert(cb_recover_journal(fs,0,visit,&count,&result)==CB_READER_OK && result.last_sequence==1);
    /* A valid checksum never excuses an invalid transaction schema. */
    assert(fs->open(fs->ctx,"journal/000000000002.log",CB_FS_CREATE_EXCLUSIVE,&h)==CB_FS_OK);
    unsigned char frame[128]; size_t written;
    assert(cb_journal_header_encode(header,2,2)==CB_JOURNAL_OK);
    assert(fs->write(fs->ctx,h,header,sizeof(header),&n)==CB_FS_OK && n==sizeof(header));
    assert(cb_journal_record_encode(frame,sizeof(frame),2,"{}",2,&written)==CB_JOURNAL_OK);
    assert(fs->write(fs->ctx,h,frame,written,&n)==CB_FS_OK && n==written);
    assert(fs->flush(fs->ctx,h)==CB_FS_OK && fs->close(fs->ctx,h)==CB_FS_OK);
    assert(fs->sync_dir(fs->ctx,"journal")==CB_FS_OK);
    count=0; assert(cb_recover_journal(fs,0,visit,&count,&result)==CB_READER_CORRUPT);
    assert(fs->open(fs->ctx,"journal/000000000002.log",CB_FS_READ,&h)==CB_FS_OK);
    assert(fs->seek(fs->ctx,h,CB_JOURNAL_HEADER_SIZE)==CB_FS_OK);
    assert(fs->read(fs->ctx,h,frame,sizeof(frame),&n)==CB_FS_OK && n==written);
    assert(fs->close(fs->ctx,h)==CB_FS_OK);
    cb_sim_fs_destroy(sim); return 0;
}

