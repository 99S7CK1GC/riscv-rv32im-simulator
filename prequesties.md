PROJECT: [what I want to build]
MY BACKGROUND: [what I already know, and what I know nothing about]
GOAL: I want to build this AND understand it well enough to debug it alone.

Please produce:

1. PREREQUISITES MAP
   List the concepts I need, in order from basics to advanced.
   Mark which ones I'm likely missing.

2. LEARNING DOCUMENT (PDF)
   - Explain each concept from first principles, with diagrams
   - Walk through the project step by step, explaining WHY
   - Show how data/control flows through the system
   - Common mistakes and how they look when they happen
   - Debugging section: symptoms -> likely causes -> how to check
   - Glossary

3. SIMULATIONS / INTERACTIVE EXERCISES
   Small simulations I can run to test my understanding
   (e.g. step through an instruction cycle, watch registers change)

4. SELF-TEST
   Questions and small challenges, with answers at the end.
   Include "break it on purpose and find the bug" exercises.

5. THE PROJECT ITSELF
   Built only after the above, so I know what I'm looking at.
Your RISC-V example

For that project, the learning document would cover:

Instruction cycle: fetch, decode, execute, memory, write-back
Datapath: how data moves between registers, ALU, and memory
Control signals: what decides which path data takes
Pipelining and hazards (later stage)

And the simulations could be:

Step through one instruction at a time and watch the PC, registers, and buses change
Predict the next state, then click to check yourself
Inject a bug (wrong control signal) and observe what breaks