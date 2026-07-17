// Buffer cache.
//
// The buffer cache is a linked list of buf structures holding
// cached copies of disk block contents.  Caching disk blocks
// in memory reduces the number of disk reads and also provides
// a synchronization point for disk blocks used by multiple processes.
//
// Interface:
// * To get a buffer for a particular disk block, call bread.
// * After changing buffer data, call bwrite to write it to disk.
// * When done with the buffer, call brelse.
// * Do not use the buffer after calling brelse.
// * Only one process at a time can use a buffer,
//     so do not keep them longer than necessary.


#include "types.h"
#include "param.h"
#include "spinlock.h"
#include "sleeplock.h"
#include "riscv.h"
#include "defs.h"
#include "fs.h"
#include "buf.h"

#define NBUCKET 13

struct bucket {
  struct spinlock lock;
  struct buf *head;
};

struct {
  struct spinlock evict_lock;
  struct buf buf[NBUF];
  struct bucket bucket[NBUCKET];
} bcache;

static uint
hash(uint dev, uint blockno)
{
  return (dev + blockno) % NBUCKET;
}

void
binit(void)
{
  struct buf *b;

  initlock(&bcache.evict_lock, "bcache.evict");
  for(int i = 0; i < NBUCKET; i++)
    initlock(&bcache.bucket[i].lock, "bcache.bucket");

  // Initially place every unused buffer in bucket zero.
  for(b = bcache.buf; b < bcache.buf+NBUF; b++){
    initsleeplock(&b->lock, "buffer");
    b->next = bcache.bucket[0].head;
    bcache.bucket[0].head = b;
  }
}

// Look through buffer cache for block on device dev.
// If not found, allocate a buffer.
// In either case, return locked buffer.
static struct buf*
bget(uint dev, uint blockno)
{
  struct buf *b, *victim;
  uint h, oldh;

  h = hash(dev, blockno);
  acquire(&bcache.bucket[h].lock);
  for(b = bcache.bucket[h].head; b; b = b->next){
    if(b->dev == dev && b->blockno == blockno &&
       (b->refcnt > 0 || b->valid)){
      b->refcnt++;
      release(&bcache.bucket[h].lock);
      acquiresleep(&b->lock);
      return b;
    }
  }
  release(&bcache.bucket[h].lock);

  // Serialize misses and eviction. Re-check after acquiring this lock so
  // two concurrent misses cannot create duplicate cached blocks.
  acquire(&bcache.evict_lock);
  acquire(&bcache.bucket[h].lock);
  for(b = bcache.bucket[h].head; b; b = b->next){
    if(b->dev == dev && b->blockno == blockno &&
       (b->refcnt > 0 || b->valid)){
      b->refcnt++;
      release(&bcache.bucket[h].lock);
      release(&bcache.evict_lock);
      acquiresleep(&b->lock);
      return b;
    }
  }
  release(&bcache.bucket[h].lock);

  for(;;){
    victim = 0;
    for(int i = 0; i < NBUCKET; i++){
      acquire(&bcache.bucket[i].lock);
      for(b = bcache.bucket[i].head; b; b = b->next)
        if(b->refcnt == 0 && (victim == 0 || b->timestamp < victim->timestamp))
          victim = b;
      release(&bcache.bucket[i].lock);
    }
    if(victim == 0)
      panic("bget: no buffers");

    oldh = hash(victim->dev, victim->blockno);
    acquire(&bcache.bucket[oldh].lock);
    if(victim->refcnt != 0){
      release(&bcache.bucket[oldh].lock);
      continue;
    }
    if(oldh != h)
      acquire(&bcache.bucket[h].lock);

    // Remove the unused victim from its old bucket.
    struct buf **pp = &bcache.bucket[oldh].head;
    while(*pp != victim)
      pp = &(*pp)->next;
    *pp = victim->next;

    victim->dev = dev;
    victim->blockno = blockno;
    victim->valid = 0;
    victim->refcnt = 1;
    victim->next = bcache.bucket[h].head;
    bcache.bucket[h].head = victim;

    if(oldh != h)
      release(&bcache.bucket[h].lock);
    release(&bcache.bucket[oldh].lock);
    release(&bcache.evict_lock);
    acquiresleep(&victim->lock);
    return victim;
  }
}

// Return a locked buf with the contents of the indicated block.
struct buf*
bread(uint dev, uint blockno)
{
  struct buf *b;

  b = bget(dev, blockno);
  if(!b->valid) {
    virtio_disk_rw(b, 0);
    b->valid = 1;
  }
  return b;
}

// Write b's contents to disk.  Must be locked.
void
bwrite(struct buf *b)
{
  if(!holdingsleep(&b->lock))
    panic("bwrite");
  virtio_disk_rw(b, 1);
}

// Release a locked buffer.
void
brelse(struct buf *b)
{
  if(!holdingsleep(&b->lock))
    panic("brelse");

  releasesleep(&b->lock);

  acquire(&bcache.bucket[hash(b->dev, b->blockno)].lock);
  b->refcnt--;
  if(b->refcnt == 0)
    b->timestamp = ticks;
  release(&bcache.bucket[hash(b->dev, b->blockno)].lock);
}

void
bpin(struct buf *b) {
  acquire(&bcache.bucket[hash(b->dev, b->blockno)].lock);
  b->refcnt++;
  release(&bcache.bucket[hash(b->dev, b->blockno)].lock);
}

void
bunpin(struct buf *b) {
  acquire(&bcache.bucket[hash(b->dev, b->blockno)].lock);
  b->refcnt--;
  release(&bcache.bucket[hash(b->dev, b->blockno)].lock);
}
