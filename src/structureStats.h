#ifndef GSIM_STRUCTURE_STATS_H
#define GSIM_STRUCTURE_STATS_H

class graph;

void recordStructurePhase(const graph& circuit, const char* phase, bool first = false);
void writeStructureSnapshot(const graph& circuit, bool atEmission);

#endif
