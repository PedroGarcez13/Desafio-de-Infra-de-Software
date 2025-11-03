#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <string.h>

// Definindo CONSTANTES como variaveis globais const
const int SZ_PAG = 1024;        // Tamanho do bloco de dados
const int CTL_Q = 4;            // Contador de Quadros (RAM)
const int CTL_P = 10;           // Contador de Páginas Virtuais
const int ADR_LIM = 10239;      // Limite do Endereço (10*1024 - 1)

// Enumeração para o estado de bits e tipo de operação
typedef enum {
    CLEAN = 0,
    DIRTY = 1
} Mod_Status_e;

typedef enum {
    READ = 'R',
    WRITE = 'W'
} Op_Type_e;

// Estrutura de Gerenciamento da Páginas (Tabela de Páginas)
typedef struct {
    int Q_ID;             // Quadro ID
    int Q_VALIDO;         // Bit de Presença (1: Presente; -1: Ausente)
    Mod_Status_e Q_MOD;   // Bit Modificado
    int T_ENTRADA;        // Timer de Entrada (para FIFO)
} PTE_REGISTRO;

// Estrutura da Memória Física (RAM)
typedef struct {
    int PAG_LIGADA;
    char Bloco_Dados[1024];
} RAM_BLOCO;

// Estrutura de Persistência (Disco)
typedef struct {
    char Setor_Dados[1024];
} DISCO_SETOR;

// VARIÁVEIS DE ESTADO (Global)
PTE_REGISTRO TAB_PAG[10];
RAM_BLOCO MEM_FISICA[4];
DISCO_SETOR AUX_DISCO[10];

int FALHAS_TOT = 0;
int CRONOMETRO = 0;
int PONTEIRO_FIFO = 0;

// -- Funções de Serviço --

void F_STATUS();
void F_INIT();
bool F_ACESSO(int END_VIR, char OP, char VAL);
void F_TRATAR_FALHA(int ID_P, char OP, char VAL, int DESLOC);
void F_SWAP_OUT(int ID_P, char *DADOS);
void F_SWAP_IN(int ID_P, char *DESTINO);
int F_OBTER_ID(int END_VIR);

// -- IMPLEMENTAÇÕES --

int F_OBTER_ID(int END_VIR) {
    return END_VIR / SZ_PAG;
}

void F_SWAP_OUT(int ID_P, char *DADOS) {
    printf("    [PERSISTENCIA] Gravando P%d de volta ao Disco...\n", ID_P);
    memcpy(AUX_DISCO[ID_P].Setor_Dados, DADOS, SZ_PAG);
    printf("    [PERSISTENCIA] Dados P%d salvos.\n", ID_P);
}

void F_SWAP_IN(int ID_P, char *DESTINO) {
    printf("    [LOAD] Carregando P%d do Disco para RAM...\n", ID_P);
    memcpy(DESTINO, AUX_DISCO[ID_P].Setor_Dados, SZ_PAG);
    printf("    [LOAD] P%d carregada.\n", ID_P);
}

void F_INIT() {
    printf("--- Iniciando Módulo de Gerenciamento ---\n");
    for (int i = 0; i < CTL_P; i++) {
        TAB_PAG[i].Q_ID = -1;
        TAB_PAG[i].Q_VALIDO = -1; // -1 como Ausente, 1 como Presente (Mudança)
        TAB_PAG[i].Q_MOD = CLEAN;
        TAB_PAG[i].T_ENTRADA = 0;

        for(int j = 0; j < SZ_PAG; j++) {
            // Inicializa dados do "disco"
            AUX_DISCO[i].Setor_Dados[j] = (char)('A' + (i % 26));
        }
    }

    for (int i = 0; i < CTL_Q; i++) {
        MEM_FISICA[i].PAG_LIGADA = -1;
        memset(MEM_FISICA[i].Bloco_Dados, 0, SZ_PAG);
    }
    printf("Setup Finalizado. Quadros Fisicos: %d\n\n", CTL_Q);
}

void F_STATUS() {
    printf("\n--- VISUALIZACAO DE ESTADO ---\n");
    printf("Memoria (Quadros): ");
    for (int i = 0; i < CTL_Q; i++) {
        int id_pag = MEM_FISICA[i].PAG_LIGADA;
        if (id_pag != -1) {
            Mod_Status_e mod = TAB_PAG[id_pag].Q_MOD;
            int t_c = TAB_PAG[id_pag].T_ENTRADA;
            printf("[Q%d: P%d (T:%d, MOD:%s)] ", i, id_pag, t_c, mod == DIRTY ? "S" : "N");
        } else {
            printf("[Q%d: LIVRE] ", i);
        }
    }
    printf("\nProxima Posicao FIFO: %d\n", PONTEIRO_FIFO);
    printf("Contador de Falhas: %d\n", FALHAS_TOT);
    printf("----------------------------\n");
}

void F_TRATAR_FALHA(int ID_P_NECESSARIA, char OP, char VAL, int DESLOC) {
    int Q_VITIMA = PONTEIRO_FIFO;
    int ID_P_VITIMA = MEM_FISICA[Q_VITIMA].PAG_LIGADA;

    printf("    [ALGORITMO FIFO] Quadro %d (Continha P%d) escolhido para substituição.\n", Q_VITIMA, ID_P_VITIMA);

    if (ID_P_VITIMA != -1) {
        // Limpar registro da vítima
        TAB_PAG[ID_P_VITIMA].Q_VALIDO = -1;
        TAB_PAG[ID_P_VITIMA].Q_ID = -1;

        if (TAB_PAG[ID_P_VITIMA].Q_MOD == DIRTY) {
            F_SWAP_OUT(ID_P_VITIMA, MEM_FISICA[Q_VITIMA].Bloco_Dados);
            TAB_PAG[ID_P_VITIMA].Q_MOD = CLEAN;
        } else {
            printf("    [SWAP] P%d estava LIMPA, descartada.\n", ID_P_VITIMA);
        }
    }

    // Carregar a nova página para o quadro livre
    F_SWAP_IN(ID_P_NECESSARIA, MEM_FISICA[Q_VITIMA].Bloco_Dados);

    // Atualizar registro
    MEM_FISICA[Q_VITIMA].PAG_LIGADA = ID_P_NECESSARIA;
    
    PTE_REGISTRO *REG_PTE = &TAB_PAG[ID_P_NECESSARIA];
    REG_PTE->Q_ID = Q_VITIMA;
    REG_PTE->Q_VALIDO = 1;
    REG_PTE->T_ENTRADA = ++CRONOMETRO;
    REG_PTE->Q_MOD = CLEAN;

    int POS_DADO = DESLOC;
    
    // Aplicar a operação pendente
    if (OP == WRITE) {
        MEM_FISICA[Q_VITIMA].Bloco_Dados[POS_DADO] = VAL;
        REG_PTE->Q_MOD = DIRTY;
        printf("    Operação W aplicada. Quadro %d marcado como MODIFICADO.\n", Q_VITIMA);
    } else {
         printf("    Operação R aplicada. Valor Lido: '%c'.\n", MEM_FISICA[Q_VITIMA].Bloco_Dados[POS_DADO]);
    }

    // Avançar o ponteiro FIFO
    PONTEIRO_FIFO = (PONTEIRO_FIFO + 1) % CTL_Q;
}

bool F_ACESSO(int END_VIR, char OP, char VAL) {
    if (END_VIR < 0 || END_VIR > ADR_LIM) {
        printf("ERRO GRAVE: Endereço %d fora do intervalo.\n", END_VIR);
        return false;
    }

    int ID_PAGINA = F_OBTER_ID(END_VIR);
    int DESLOCAMENTO = END_VIR % SZ_PAG;
    PTE_REGISTRO *REG_PTE = &TAB_PAG[ID_PAGINA];

    printf("Acesso Solicitado: End %d (P%d, Offset %d) | Tipo: %c\n",
           END_VIR, ID_PAGINA, DESLOCAMENTO, OP);

    if (REG_PTE->Q_VALIDO == 1) {
        // --- HIT ---
        int ID_QUADRO = REG_PTE->Q_ID;
        printf("    [HIT] P%d presente no Quadro %d.\n", ID_PAGINA, ID_QUADRO);

        if (OP == WRITE) {
            MEM_FISICA[ID_QUADRO].Bloco_Dados[DESLOCAMENTO] = VAL;
            REG_PTE->Q_MOD = DIRTY;
            printf("    Dados gravados. Quadro %d marcado como MODIFICADO.\n", ID_QUADRO);
        } else {
            printf("    Dados lidos: '%c'\n", MEM_FISICA[ID_QUADRO].Bloco_Dados[DESLOCAMENTO]);
        }
        return true;

    } else {
        // --- FALHA ---
        printf("    [FALHA DE PÁGINA] P%d ausente.\n", ID_PAGINA);
        FALHAS_TOT++;
        F_TRATAR_FALHA(ID_PAGINA, OP, VAL, DESLOCAMENTO);
        return false;
    }
}

int main() {
    F_INIT();

    printf("--- INICIANDO RASTREIO DE EXECUÇÃO ---\n");
    
    // Sequência de Teste: Exatamente a mesma lógica
    F_ACESSO(0, READ, 0);    
    F_ACESSO(1024, READ, 0); 
    F_ACESSO(2048, READ, 0); 
    F_ACESSO(3072, READ, 0); 
    F_STATUS();

    F_ACESSO(1024, WRITE, 'X'); 
    F_STATUS();
    
    F_ACESSO(4096, READ, 0); 
    F_STATUS();
    
    F_ACESSO(5120, READ, 0); 
    F_STATUS();

    F_ACESSO(4096, WRITE, 'Z'); 
    F_STATUS();

    F_ACESSO(6144, READ, 0);
    F_STATUS();
    
    printf("\n--- RASTREIO CONCLUÍDO ---\n");
    printf("Total de Falhas: %d\n", FALHAS_TOT);
    
    return 0;
}