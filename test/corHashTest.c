//
// FILE            corHashTest.c
//
// AUTHOR          Ken Zangelin
//
// Copyright 2026 Seamware
// SPDX-License-Identifier: Apache-2.0
//
#include <stdio.h>                      // snprintf
#include <string.h>                     // strcmp

#include "corAlloc/corAllocLib.h"       // CorAlloc, corAllocBufferInit, corAllocBufferReset
#include "corBase/corUnitTest.h"        // COR_TEST, COR_CHECK*
#include "corHash/corHash.h"

#include "mocks.h"                      // mallocMock


typedef struct Room
{
  char  name[16];
  int   floor;
} Room;


static int hashCalls    = 0;
static int compareCalls = 0;

static unsigned int charSum(const char* name)          // "ab" and "ba" have the same code
{
  unsigned int code = 0;

  ++hashCalls;
  while (*name != 0)
    code += (unsigned char) *name++;
  return code;
}

static unsigned int highCode(const char* name)         // codes that are negative as an int
{
  return 0xFFFFFFF0u + (unsigned char) name[0] % 16;
}

static int nameCompare(const char* name, void* itemP)
{
  ++compareCalls;
  return strcmp(name, ((Room*) itemP)->name);
}

static int firstCharCompare(const char* name, void* itemP)
{
  return name[0] - ((Room*) itemP)->name[0];
}

#if defined(__linux__)    // mocks
static int left = 0;                                   // blocks until malloc fails

static void* mallocUntil(size_t size)
{
  return (left-- > 0) ? __real_malloc(size) : NULL;
}
#endif  // mocks


//
// allOperations - 200 items in and out of a table of 'slots' slots
//
static void allOperations(CorAlloc* kaP, CorHashCodeFunction hash, int slots)
{
  static Room    roomV[200];
  CorHashTable*  tableP = corHashTableCreate(kaP, hash, nameCompare, slots);

  for (int ix = 0; ix < 200; ix++)
  {
    snprintf(roomV[ix].name, sizeof(roomV[ix].name), "room%d", ix);
    COR_CHECK(corHashItemLookup(tableP, roomV[ix].name) == NULL);
    COR_CHECK_INT(corHashItemAdd(tableP, roomV[ix].name, &roomV[ix]), 0);
  }

  for (int ix = 0; ix < 200; ix++)
  {
    COR_CHECK(corHashItemLookup(tableP, roomV[ix].name) == &roomV[ix]);
    COR_CHECK(corHashItemLookupWithCode(tableP, roomV[ix].name, hash(roomV[ix].name)) == &roomV[ix]);
    COR_CHECK(corHashItemCustomLookup(tableP, roomV[ix].name, nameCompare) == &roomV[ix]);
    COR_CHECK(corHashItemLookupInAllSlots(tableP, roomV[ix].name, nameCompare) == &roomV[ix]);
  }

  COR_CHECK_INT(corHashItemRemove(tableP, "room200"), -1);
  COR_CHECK(corHashItemLookupInAllSlots(tableP, "room200", nameCompare) == NULL);
  COR_CHECK(corHashItemCustomLookup(tableP, "room200", nameCompare) == NULL);

  for (int ix = 0; ix < 200; ix += 2)
  {
    COR_CHECK_INT(corHashItemRemove(tableP, roomV[ix].name), 0);
    COR_CHECK_INT(corHashItemRemove(tableP, roomV[ix].name), -1);
  }

  for (int ix = 0; ix < 200; ix++)
    COR_CHECK(corHashItemLookup(tableP, roomV[ix].name) == ((ix % 2 == 0) ? NULL : &roomV[ix]));

  corHashRelease(tableP);
}


COR_TEST(everyNumberOfSlots)
{
  for (int slots = 1; slots <= 33; slots++)
    allOperations(NULL, charSum, slots);
  allOperations(NULL, charSum, 1024);
}


COR_TEST(codesOverIntMax)
{
  allOperations(NULL, highCode, 7);
  allOperations(NULL, highCode, 16);
}


COR_TEST(inAnAllocator)
{
  CorAlloc ka;
  char     buf[1024];

  corAllocBufferInit(&ka, buf, sizeof(buf), 4096, NULL, "test");
  allOperations(&ka, charSum, 7);
  allOperations(&ka, charSum, 1024);                                  // the slots alone are more than a buffer
  corAllocBufferReset(&ka, false);
}


COR_TEST(theMaskIsForPowersOfTwoOnly)
{
  int slotsV[] = { 1, 2, 3, 6, 8, 100, 256 };
  int maskV[]  = { 0, 1, 0, 0, 7,   0, 255 };

  for (int ix = 0; ix < 7; ix++)
  {
    CorHashTable* tableP = corHashTableCreate(NULL, charSum, nameCompare, slotsV[ix]);

    COR_CHECK_INT(tableP->arraySize, slotsV[ix]);
    COR_CHECK_INT(tableP->mask, maskV[ix]);
    corHashRelease(tableP);
  }
}


COR_TEST(sameCodeOtherName)
{
  CorHashTable* tableP = corHashTableCreate(NULL, charSum, nameCompare, 8);
  Room          ab     = { "ab", 1 };
  Room          ba     = { "ba", 2 };

  corHashItemAdd(tableP, "ab", &ab);
  COR_CHECK(corHashItemLookup(tableP, "ba") == NULL);
  COR_CHECK(corHashItemCustomLookup(tableP, "ba", nameCompare) == NULL);
  COR_CHECK_INT(corHashItemRemove(tableP, "ba"), -1);

  corHashItemAdd(tableP, "ba", &ba);
  COR_CHECK(corHashItemLookup(tableP, "ab") == &ab);
  COR_CHECK(corHashItemLookup(tableP, "ba") == &ba);

  COR_CHECK_INT(corHashItemRemove(tableP, "ab"), 0);                   // the last in its list
  COR_CHECK(corHashItemLookup(tableP, "ba") == &ba);
  corHashRelease(tableP);
}


COR_TEST(sameSlotOtherCodeIsNotCompared)
{
  CorHashTable* tableP = corHashTableCreate(NULL, charSum, nameCompare, 8);
  Room          room   = { "a", 1 };

  corHashItemAdd(tableP, "a", &room);
  compareCalls = 0;
  COR_CHECK(corHashItemLookup(tableP, "i") == NULL);                   // 'a' + 8
  COR_CHECK_INT(compareCalls, 0);
  COR_CHECK(corHashItemLookup(tableP, "a") == &room);
  COR_CHECK_INT(compareCalls, 1);
  corHashRelease(tableP);
}


COR_TEST(theLastAddedOfAName)
{
  CorHashTable* tableP = corHashTableCreate(NULL, charSum, nameCompare, 8);
  Room          first  = { "a", 1 };
  Room          second = { "a", 2 };

  corHashItemAdd(tableP, "a", &first);
  corHashItemAdd(tableP, "a", &second);
  COR_CHECK(corHashItemLookup(tableP, "a") == &second);
  COR_CHECK_INT(corHashItemRemove(tableP, "a"), 0);
  COR_CHECK(corHashItemLookup(tableP, "a") == &first);
  corHashRelease(tableP);
}


COR_TEST(lookupWithCodeDoesNotHash)
{
  CorHashTable* tableP = corHashTableCreate(NULL, charSum, nameCompare, 8);
  Room          room   = { "a", 1 };

  corHashItemAdd(tableP, "a", &room);
  hashCalls = 0;
  COR_CHECK(corHashItemLookupWithCode(tableP, "a", 'a') == &room);
  COR_CHECK(corHashItemLookupWithCode(tableP, "a", 'a' + 8) == NULL);  // the wrong code
  COR_CHECK_INT(hashCalls, 0);
  corHashRelease(tableP);
}


COR_TEST(customCompare)
{
  CorHashTable* tableP = corHashTableCreate(NULL, charSum, nameCompare, 8);
  Room          room   = { "ad", 1 };

  corHashItemAdd(tableP, "ad", &room);
  COR_CHECK(corHashItemLookup(tableP, "bc") == NULL);
  COR_CHECK(corHashItemCustomLookup(tableP, "bc", firstCharCompare) == NULL);
  COR_CHECK(corHashItemCustomLookup(tableP, "a", firstCharCompare) == NULL);              // another code
  COR_CHECK(corHashItemLookupInAllSlots(tableP, "a", firstCharCompare) == &room);         // the code is not looked at
  corHashRelease(tableP);
}


COR_TEST(noSlots)
{
  CorAlloc ka;
  char     buf[1024];

  corAllocBufferInit(&ka, buf, sizeof(buf), 4096, NULL, "test");
  for (int slots = -2; slots <= 0; slots++)
  {
    COR_CHECK(corHashTableCreate(NULL, charSum, nameCompare, slots) == NULL);
    COR_CHECK(corHashTableCreate(&ka, charSum, nameCompare, slots) == NULL);
  }
}


#if defined(__linux__)    // mocks
COR_TEST(outOfMemory)
{
  Room          room   = { "a", 1 };
  CorHashTable* tableP = corHashTableCreate(NULL, charSum, nameCompare, 8);

  mallocMock = mallocUntil;
  left = 0;
  COR_CHECK(corHashTableCreate(NULL, charSum, nameCompare, 8) == NULL);
  left = 1;
  COR_CHECK(corHashTableCreate(NULL, charSum, nameCompare, 8) == NULL);
  left = 0;
  COR_CHECK_INT(corHashItemAdd(tableP, "a", &room), -1);
  mallocMock = NULL;

  COR_CHECK(corHashItemLookup(tableP, "a") == NULL);
  COR_CHECK_INT(corHashItemAdd(tableP, "a", &room), 0);
  COR_CHECK(corHashItemLookup(tableP, "a") == &room);
  corHashRelease(tableP);
}


COR_TEST(outOfMemoryInAnAllocator)
{
  CorAlloc      ka;
  char          buf[80] __attribute__((aligned(8)));
  Room          room = { "a", 1 };
  CorHashTable* tableP;

  corAllocBufferInit(&ka, buf, sizeof(buf), 4096, NULL, "test");
  mallocMock = mallocUntil;
  left = 0;
  COR_CHECK(corHashTableCreate(&ka, charSum, nameCompare, 64) == NULL);      // the table fits in buf, its slots do not

  corAllocBufferInit(&ka, buf, sizeof(buf), 4096, NULL, "test");
  tableP = corHashTableCreate(&ka, charSum, nameCompare, 1);
  COR_CHECK(tableP != NULL);
  if (tableP != NULL)
  {
    int added = 0;

    while ((added < 10) && (corHashItemAdd(tableP, "a", &room) == 0))
      ++added;
    COR_CHECK_INT(added, (80 - sizeof(CorHashTable) - sizeof(CorHashListItem*)) / sizeof(CorHashListItem));
    COR_CHECK(corHashItemLookup(tableP, "a") == ((added > 0) ? &room : NULL));
  }

  corAllocBufferInit(&ka, buf, 8, 4096, NULL, "test");
  COR_CHECK(corHashTableCreate(&ka, charSum, nameCompare, 8) == NULL);       // the table itself
}
#endif  // mocks
