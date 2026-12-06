#include "main.h"
#include "stm32l432xx.h"
#include <stdio.h>

#define MODO_LOCAL          0      // Juego local (sin celular)
#define MODO_APP            1      // Juego utilizando la aplicacion
#define MODO_MULTIJUGADOR   2      // Modo de juego con aplicacion
#define MODO_PUNTAJE        3      // Agrego un nuevo modo que me dijo Elian en la ultima consulta

#define MAX_SECUENCIA       100    // Longitud maxima de la secuencia de colores

// Pantalla LCD con PCF8574T
#define LCD_DIRECCION   0x27       // Dirección I2C del modulo
#define LCD_BIT_RS      (1U << 0)  // Seleccion entre comando 0 y dato 1
#define LCD_BIT_RW      (1U << 1)  // Seleccion entre escritura 0 y lectura 1
#define LCD_BIT_E       (1U << 2)  // Enable para validar el dato
#define LCD_BIT_LUZ     (1U << 3)  // Control de la retroiluminación de la pantalla
#define LCD_CMD_LIMPIAR 0x01       // Borra el contenido del LCD
#define LCD_CMD_LINEA1  0x80       // Dirección de la primera línea
#define LCD_CMD_LINEA2  0xC0       // Dirección de la segunda línea

// Hago una maquina de estados siguiendo lo que dijo Danilo en la consulta
typedef enum {
    ESTADO_APAGADO,
    ESTADO_INICIAL,
    ESTADO_JUEGO,
    ESTADO_FINAL
} EstadoJuego_t;

// Una maquina de estodos unicamente para el juego
typedef enum {
    SUB_GENERAR_PASO,
    SUB_MOSTRAR_SECUENCIA,
    SUB_ESPERAR_JUGADOR
} SubEstadoJuego_t;

volatile EstadoJuego_t estado_actual = ESTADO_APAGADO;      // Estado principal de la maquina de estados
SubEstadoJuego_t sub_estado_actual = SUB_GENERAR_PASO;      // Subestado actual del juego

//Variables para puntajes
uint32_t score = 0;                 // Puntaje de la partida actual
uint8_t jugador_actual = 1;         // Jugador que se encuentra jugando (1 o 2)
uint32_t score_j1 = 0;              // Puntaje obtenido por el jugador 1
uint32_t score_j2 = 0;              // Puntaje obtenido por el jugador 2

uint32_t record_local = 0;          // Mejor puntaje alcanzado en modo local
uint32_t ultimo_local = 0;          // Ultimo puntaje obtenido en modo local
uint32_t record_app = 0;            // Mejor puntaje alcanzado en modo Bluetooth
uint32_t ultimo_app = 0;            // Ultimo puntaje obtenido en modo Bluetooth

uint8_t sub_modo_puntaje = 0;       // Selecciona la pantalla mostrada en el modo puntajes

//Banderas
volatile uint8_t bandera_primera_vez_inicial = 1;   // Indica el primer ingreso al estado inicial
volatile uint8_t bandera_primera_vez_final = 1;     // Indica el primer ingreso al estado final

volatile uint8_t flag_boton_rojo = 0;
volatile uint8_t flag_boton_verde = 0;
volatile uint8_t flag_boton_azul = 0;
volatile uint8_t flag_boton_amarillo = 0;
volatile uint8_t flag_boton_power = 0;
volatile uint8_t flag_boton_mode = 0;

volatile uint32_t ms_ticks = 0;	// Contador por SysTick.

volatile uint32_t tiempo_ultimo_rojo = 0;
volatile uint32_t tiempo_ultimo_verde = 0;
volatile uint32_t tiempo_ultimo_azul = 0;
volatile uint32_t tiempo_ultimo_amarillo = 0;
volatile uint32_t tiempo_ultimo_power = 0;
volatile uint32_t tiempo_ultimo_mode = 0;

//Variables de juego
uint32_t velocidad_juego = 400;            // Tiempo de visualizacion de cada color
uint8_t secuencia[MAX_SECUENCIA];          // Vector donde se almacena la secuencia del juego
uint32_t longitud_secuencia = 0;           // Cantidad de colores que posee la secuencia
uint32_t indice_jugador = 0;               // Posición actual evaluada del jugador
uint8_t color_erroneo = 0;                 // Color incorrecto presionado por el jugador
uint8_t modo_juego = MODO_LOCAL;           // Modo de juego seleccionado
uint8_t dificultad;                        // Dificultad actual determinada por el ADC
uint8_t dificultad_anterior = 0;           // Última dificultad mostrada en pantalla
uint8_t mostrando_dificultad = 0;          // Indica si se está mostrando la dificultad
uint32_t tiempo_mostrar_dificultad = 0;    // Instante en que comenzó a mostrarse la dificultad
uint8_t pantalla_apagado = 1;              // Evita redibujar continuamente la pantalla de apagado

// Variables utilizadas para Bluetooth
char rx_buffer[50];                        // Buffer donde se almacenan los datos recibidos
uint8_t rx_indice = 0;                     // Posición actual dentro del buffer de recepción
volatile uint8_t flag_secuencia_app = 0;   // Indica que se recibió una secuencia completa
volatile uint32_t limite_secuencia_app = 0;// Cantidad de colores recibidos desde la aplicación

// Configuracion del clock a 80MHz sacada de los labos
void Configurar_Clock(void) {
    RCC->CR |= RCC_CR_MSION;
    while (!(RCC->CR & RCC_CR_MSIRDY));
    RCC->CR = (RCC->CR & ~RCC_CR_MSIRANGE) | RCC_CR_MSIRANGE_6;
    RCC->PLLCFGR &= ~(RCC_PLLCFGR_PLLSRC | RCC_PLLCFGR_PLLM | RCC_PLLCFGR_PLLN | RCC_PLLCFGR_PLLR);
    RCC->PLLCFGR |= RCC_PLLCFGR_PLLSRC_MSI;
    RCC->PLLCFGR |= (0b000 << RCC_PLLCFGR_PLLM_Pos);
    RCC->PLLCFGR |= (40 << RCC_PLLCFGR_PLLN_Pos);
    RCC->PLLCFGR |= RCC_PLLCFGR_PLLREN;
    RCC->PLLCFGR |= (0b00 << RCC_PLLCFGR_PLLR_Pos);
    RCC->CR |= RCC_CR_PLLON;
    while (!(RCC->CR & RCC_CR_PLLRDY));
    FLASH->ACR = (FLASH->ACR & ~FLASH_ACR_LATENCY) | FLASH_ACR_LATENCY_4WS;
    FLASH->ACR |= FLASH_ACR_DCEN | FLASH_ACR_ICEN | FLASH_ACR_PRFTEN;
    RCC->CFGR = (RCC->CFGR & ~RCC_CFGR_SW) | RCC_CFGR_SW_PLL;
    while ((RCC->CFGR & RCC_CFGR_SWS) != RCC_CFGR_SWS_PLL);

    SysTick->LOAD = 80000 - 1;
    SysTick->VAL = 0;
    SysTick->CTRL = SysTick_CTRL_CLKSOURCE_Msk | SysTick_CTRL_TICKINT_Msk | SysTick_CTRL_ENABLE_Msk;
}

// Configuracion de todos los pines
void Configurar_Pines(void)
{
    // Habilita los clock
    RCC->AHB2ENR |= (RCC_AHB2ENR_GPIOAEN | RCC_AHB2ENR_GPIOBEN);
    RCC->APB2ENR |= RCC_APB2ENR_USART1EN;

    // PA0 PA1 PA3 y PA4 como salidas para los leds amarillo, azul, verde y rojo
    GPIOA->MODER &= ~(GPIO_MODER_MODE0 | GPIO_MODER_MODE1 | GPIO_MODER_MODE3 | GPIO_MODER_MODE4);
    GPIOA->MODER |=  (GPIO_MODER_MODE0_0 | GPIO_MODER_MODE1_0 | GPIO_MODER_MODE3_0 | GPIO_MODER_MODE4_0);

    // PA8 PA11 y PA12 como entradas con pull up para los botones rojo, verde y POWER
    GPIOA->MODER &= ~(GPIO_MODER_MODE8 | GPIO_MODER_MODE11 | GPIO_MODER_MODE12);
    GPIOA->PUPDR &= ~(GPIO_PUPDR_PUPD8 | GPIO_PUPDR_PUPD11 | GPIO_PUPDR_PUPD12);
    GPIOA->PUPDR |=  (GPIO_PUPDR_PUPD8_0 | GPIO_PUPDR_PUPD11_0 | GPIO_PUPDR_PUPD12_0);

    // PB0 PB4 y PB5 como entradas con pull up para los botones MODE, amarillo y azul
    GPIOB->MODER &= ~(GPIO_MODER_MODE0 | GPIO_MODER_MODE4 | GPIO_MODER_MODE5);
    GPIOB->PUPDR &= ~(GPIO_PUPDR_PUPD0 | GPIO_PUPDR_PUPD4 | GPIO_PUPDR_PUPD5);
    GPIOB->PUPDR |=  (GPIO_PUPDR_PUPD0_0 | GPIO_PUPDR_PUPD4_0 | GPIO_PUPDR_PUPD5_0);

    // PB3 como salida para saber si esta prendiod o apagado
    GPIOB->MODER &= ~(GPIO_MODER_MODE3);
    GPIOB->MODER |=  (GPIO_MODER_MODE3_0);

    // PB1 como salida para el buzzer
    GPIOB->MODER &= ~(GPIO_MODER_MODE1);
    GPIOB->MODER |=  (GPIO_MODER_MODE1_1);
    GPIOB->AFR[0] &= ~(GPIO_AFRL_AFSEL1);
    GPIOB->AFR[0] |=  (1 << GPIO_AFRL_AFSEL1_Pos);

    // PA6 para el potenciometro
    GPIOA->MODER |= (GPIO_MODER_MODE6_0 | GPIO_MODER_MODE6_1);

    // PA9 y PA10 como USART1 TX y RX para el modulo Bluetooth
    GPIOA->MODER &= ~(GPIO_MODER_MODE9 | GPIO_MODER_MODE10);
    GPIOA->MODER |=  (GPIO_MODER_MODE9_1 | GPIO_MODER_MODE10_1);
    GPIOA->OTYPER |= (GPIO_OTYPER_OT9 | GPIO_OTYPER_OT10);
    GPIOA->PUPDR &= ~(GPIO_PUPDR_PUPD9 | GPIO_PUPDR_PUPD10);
    GPIOA->PUPDR |=  (GPIO_PUPDR_PUPD9_0 | GPIO_PUPDR_PUPD10_0);
    GPIOA->AFR[1] &= ~(GPIO_AFRH_AFSEL9 | GPIO_AFRH_AFSEL10);
    GPIOA->AFR[1] |=  (4 << GPIO_AFRH_AFSEL9_Pos) | (4 << GPIO_AFRH_AFSEL10_Pos);

    // PB6 y PB7 como I2C1 SCL y SDA para la pantalla LCD
    GPIOB->MODER &= ~(GPIO_MODER_MODE6 | GPIO_MODER_MODE7);
    GPIOB->MODER |=  (GPIO_MODER_MODE6_1 | GPIO_MODER_MODE7_1);
    GPIOB->AFR[0] &= ~(GPIO_AFRL_AFSEL6 | GPIO_AFRL_AFSEL7);
    GPIOB->AFR[0] |=  (7 << GPIO_AFRL_AFSEL6_Pos) | (7 << GPIO_AFRL_AFSEL7_Pos);
}


//ACLARACION: USAMOS SYSTICK EN LUGAR DE UN TIMER COMO CONTADOR (lo que hicimos en el labo 2)
void SysTick_Handler(void) {
    ms_ticks++;
}

void Delay_ms(uint32_t ms) {
    uint32_t tick_inicio = ms_ticks;
    while ((ms_ticks - tick_inicio) < ms);
}

////////////////////////////////////////////////////////////////7//
void Configurar_Interrupciones(void)
{
    RCC->APB2ENR |= RCC_APB2ENR_SYSCFGEN; // Habilita SYSCFG para usar EXTI

    SYSCFG->EXTICR[0] &= ~(SYSCFG_EXTICR1_EXTI0);
    SYSCFG->EXTICR[0] |=  (1 << SYSCFG_EXTICR1_EXTI0_Pos); // EXTI0 en PB0 modo

    SYSCFG->EXTICR[1] &= ~(SYSCFG_EXTICR2_EXTI4 | SYSCFG_EXTICR2_EXTI5);
    SYSCFG->EXTICR[1] |=  (1 << SYSCFG_EXTICR2_EXTI4_Pos) | (1 << SYSCFG_EXTICR2_EXTI5_Pos); // EXTI4 PB4 amarillo y EXTI5 PB5 azul

    SYSCFG->EXTICR[2] &= ~(SYSCFG_EXTICR3_EXTI8 | SYSCFG_EXTICR3_EXTI11); // EXTI8 PA8 rojo y EXTI11 PA11 verde
    SYSCFG->EXTICR[3] &= ~(SYSCFG_EXTICR4_EXTI12); // EXTI12 PA12 power

    EXTI->IMR1 |= (EXTI_IMR1_IM0 | EXTI_IMR1_IM4 | EXTI_IMR1_IM5 | EXTI_IMR1_IM8 | EXTI_IMR1_IM11 | EXTI_IMR1_IM12); // Habilitamos las lineas EXTI usadas
    EXTI->FTSR1 |= (EXTI_FTSR1_FT0 | EXTI_FTSR1_FT4 | EXTI_FTSR1_FT5 | EXTI_FTSR1_FT8 | EXTI_FTSR1_FT11 | EXTI_FTSR1_FT12); // Interrupcion por flanco descendente

    NVIC_EnableIRQ(EXTI0_IRQn);
    NVIC_EnableIRQ(EXTI4_IRQn);
    NVIC_EnableIRQ(EXTI9_5_IRQn);
    NVIC_EnableIRQ(EXTI15_10_IRQn);
}

void EXTI0_IRQHandler(void)
{
    if (EXTI->PR1 & EXTI_PR1_PIF0) { // Si interrumpio PB0
        EXTI->PR1 = EXTI_PR1_PIF0; // Limpia flag EXTI0
        if (ms_ticks - tiempo_ultimo_mode > 200) {
            flag_boton_mode = 1; // Marca boton mode
            tiempo_ultimo_mode = ms_ticks; // Guarda tiempo
        }
    }
}

void EXTI4_IRQHandler(void)
{
    if (EXTI->PR1 & EXTI_PR1_PIF4) {
        EXTI->PR1 = EXTI_PR1_PIF4;
        if (ms_ticks - tiempo_ultimo_amarillo > 100) {
            flag_boton_amarillo = 1;
            tiempo_ultimo_amarillo = ms_ticks;
        }
    }
}

void EXTI9_5_IRQHandler(void)
{
    if (EXTI->PR1 & EXTI_PR1_PIF5) {
        EXTI->PR1 = EXTI_PR1_PIF5;
        if (ms_ticks - tiempo_ultimo_azul > 100) {
            flag_boton_azul = 1;
            tiempo_ultimo_azul = ms_ticks;
        }
    }

    if (EXTI->PR1 & EXTI_PR1_PIF8) {
        EXTI->PR1 = EXTI_PR1_PIF8;
        if (ms_ticks - tiempo_ultimo_rojo > 100) {
            flag_boton_rojo = 1;
            tiempo_ultimo_rojo = ms_ticks;
        }
    }
}

void EXTI15_10_IRQHandler(void)
{
    if (EXTI->PR1 & EXTI_PR1_PIF11) {
        EXTI->PR1 = EXTI_PR1_PIF11;
        if (ms_ticks - tiempo_ultimo_verde > 100) {
            flag_boton_verde = 1;
            tiempo_ultimo_verde = ms_ticks;
        }
    }

    if (EXTI->PR1 & EXTI_PR1_PIF12) {
        EXTI->PR1 = EXTI_PR1_PIF12;
        if (ms_ticks - tiempo_ultimo_power > 200) {
            if (estado_actual == ESTADO_APAGADO) { // Si estaba apagado
                estado_actual = ESTADO_INICIAL; // Pasa al menu
                bandera_primera_vez_inicial = 1; // Fuerza actualizar pantalla
            } else { // Si estaba prendido
                pantalla_apagado = 1; // Fuerza pantalla apagado
                estado_actual = ESTADO_APAGADO; // Apaga el juego
                flag_secuencia_app = 0; // Borra secuencia BT
                limite_secuencia_app = 0; // Borra largo BT
                rx_indice = 0; // Reinicia buffer BT
            }
            tiempo_ultimo_power = ms_ticks; // Guarda tiempo
        }
    }
}

// Configuracion del buzzer
void Configurar_PWM_Buzzer(void)
{
    RCC->APB2ENR |= RCC_APB2ENR_TIM1EN;
    TIM1->PSC = 80 - 1; //
    TIM1->ARR = 1000 - 1;
    TIM1->CCMR2 &= ~(TIM_CCMR2_OC3M | TIM_CCMR2_CC3S); // Limpia config de canal 3
    TIM1->CCMR2 |= (TIM_CCMR2_OC3M_1 | TIM_CCMR2_OC3M_2 | TIM_CCMR2_OC3PE); // PWM modo 1 en CH3
    TIM1->CCER &= ~(TIM_CCER_CC3P | TIM_CCER_CC3NP | TIM_CCER_CC3E); // Limpia polaridad y salida CH3
    TIM1->CCER |= TIM_CCER_CC3NE; // Habilita salida complementaria CH3N
    TIM1->BDTR |= TIM_BDTR_MOE; // Habilita salida principal de TIM1
    TIM1->CCR3 = 0; // Duty en cero para arrancar sin sonido
    TIM1->CR1 |= TIM_CR1_CEN; // Arranca el timer
}

// Configuracion del ADC
void Configurar_ADC(void)
{
    RCC->CCIPR |= (3 << RCC_CCIPR_ADCSEL_Pos); // Selecciona el clock del ADC
    RCC->AHB2ENR |= RCC_AHB2ENR_ADCEN;
    ADC1->CR &= ~ADC_CR_DEEPPWD;
    ADC1->CR |= ADC_CR_ADVREGEN; // Regulador interno
    Delay_ms(20);
    ADC1->CR |= ADC_CR_ADEN; // Habilita el ADC
    while(!(ADC1->ISR & ADC_ISR_ADRDY)); // Espera ADC listo
    ADC1->SQR1 &= ~(ADC_SQR1_L); // Una sola conversion
    ADC1->SQR1 &= ~(ADC_SQR1_SQ1); // Limpia canal anterior
    ADC1->SQR1 |= (11 << ADC_SQR1_SQ1_Pos); // Selecciona canal 11 PA6
    ADC1->SMPR2 |= (7 << ADC_SMPR2_SMP11_Pos); // Tiempo de muestreo maximo
}

uint32_t Leer_ADC(void)
{
    ADC1->CR |= ADC_CR_ADSTART; // Inicia conversion
    while(!(ADC1->ISR & ADC_ISR_EOC)); // Espera fin de conversion
    return ADC1->DR; // Devuelve valor leido
}

//Configuraion del I2C
void Configurar_I2C1(void)//Inicializa el periférico I2C1.
{
    // Habilito el clock del periferico I2C1
    RCC->APB1ENR1 |= RCC_APB1ENR1_I2C1EN;

    // Selecciono la fuente de clock para el I2C1
    RCC->CCIPR &= ~RCC_CCIPR_I2C1SEL;
    RCC->CCIPR |= (1U << RCC_CCIPR_I2C1SEL_Pos); //PAG 234

    // Deshabilito el I2C antes de tocar la configuracion
    I2C1->CR1 &= ~I2C_CR1_PE;

    // Limpio los registros principales
    I2C1->CR1 = 0;
    I2C1->CR2 = 0;

    // Configuro los tiempos del bus I2C
    // Este valor define los tiempos de SCL y SDA
    I2C1->TIMINGR = 0x10909CEC; //pag 1185

    // Habilito el periferico I2C1
    I2C1->CR1 |= I2C_CR1_PE; //manual
}

void I2C_Enviar_Byte(uint8_t direccion, uint8_t dato)
{
    uint32_t timeout = 100000; //  //sirve para evitar un bucle infinito.

    // Espero a que el bus I2C este libre
    while ((I2C1->ISR & I2C_ISR_BUSY) && timeout--){}

    // Limpio una posible bandera de STOP anterior
    I2C1->ICR |= I2C_ICR_STOPCF;

    // Limpio CR2 para preparar una nueva transferencia
    I2C1->CR2 = 0;

    // Cargo la direccion del esclavo
    I2C1->CR2 |= ((uint32_t)direccion << 1);

    // Indico que se va a enviar un solo byte
    I2C1->CR2 |= (1U << I2C_CR2_NBYTES_Pos);

    // Pido que el STOP se genere solo al terminar
    I2C1->CR2 |= I2C_CR2_AUTOEND; //genera STOP automáticamente

    // Genero la condicion START
    I2C1->CR2 |= I2C_CR2_START;

    timeout = 100000; //reinicio timeout

    // Espero a que el registro de transmision este listo
    while (!(I2C1->ISR & I2C_ISR_TXIS) && timeout--){}

    // Envio el byte
    I2C1->TXDR = dato;

    timeout = 100000;

    // Espero a que termine la transferencia
    while (!(I2C1->ISR & I2C_ISR_STOPF) && timeout--){}

    // Limpio la bandera de STOP
    I2C1->ICR |= I2C_ICR_STOPCF;
}

void LCD_Enviar_Comando(uint8_t comando)
{
    uint8_t datos[4];

    // En modo 4 bits mando primero el nibble alto y despues el bajo
    // Para cada nibble hago un pulso en Enable
    datos[0] = (comando & 0xF0) | LCD_BIT_LUZ | LCD_BIT_E;
    datos[1] = (comando & 0xF0) | LCD_BIT_LUZ;
    datos[2] = ((comando << 4) & 0xF0) | LCD_BIT_LUZ | LCD_BIT_E;
    datos[3] = ((comando << 4) & 0xF0) | LCD_BIT_LUZ;

    // Envio los 4 estados al expansor PCF8574
    for (int i = 0; i < 4; i++)
        I2C_Enviar_Byte(LCD_DIRECCION, datos[i]);

    Delay_ms(1);
}

void LCD_Enviar_Dato(uint8_t dato)
{
    uint8_t datos[4];

    // Igual que con los comandos, pero con RS en 1
    // RS en 1 le indica al LCD que esto es un caracter
    datos[0] = (dato & 0xF0) | LCD_BIT_LUZ | LCD_BIT_RS | LCD_BIT_E;
    datos[1] = (dato & 0xF0) | LCD_BIT_LUZ | LCD_BIT_RS;
    datos[2] = ((dato << 4) & 0xF0) | LCD_BIT_LUZ | LCD_BIT_RS | LCD_BIT_E;
    datos[3] = ((dato << 4) & 0xF0) | LCD_BIT_LUZ | LCD_BIT_RS;

    // Envio los 4 estados al LCD por I2C
    for (int i = 0; i < 4; i++)
        I2C_Enviar_Byte(LCD_DIRECCION, datos[i]);

    Delay_ms(1);
}

void LCD_Inicializar(void)
{
    // Espero el arranque del LCD despues de alimentar el modulo
    Delay_ms(50);

    // Secuencia tipica de arranque del LCD
    // Se manda 0x30 varias veces para asegurar el modo inicial
    for (int i = 0; i < 3; i++) //se hace porque el LCD inicialmente puede no saber todavía si va a trabajar en 8 bits o 4 bits.
    {
        I2C_Enviar_Byte(LCD_DIRECCION, 0x30 | LCD_BIT_LUZ | LCD_BIT_E); //Envía 0x30 con Backlight = 1, Enable = 1
        Delay_ms(1);
        I2C_Enviar_Byte(LCD_DIRECCION, 0x30 | LCD_BIT_LUZ); //envio 0x30 con Enable = 0
        Delay_ms(5);
    }

    // Paso el LCD a modo de 4 bits
    I2C_Enviar_Byte(LCD_DIRECCION, 0x20 | LCD_BIT_LUZ | LCD_BIT_E); //Envía 0x20 con E = 1. Este comando indica que se quiere pasar al modo de 4 bits.
    Delay_ms(1);
    I2C_Enviar_Byte(LCD_DIRECCION, 0x20 | LCD_BIT_LUZ); //Envía 0x20 con E = 0, generando el pulso de Enable. Preparado para recibir datos en modo 4 bits
    Delay_ms(5);

    // Configuracion final del display
    LCD_Enviar_Comando(0x28); // 4 bits y 2 lineas. Matriz de 5*8
    LCD_Enviar_Comando(0x0C); // Display encendido sin cursor
    LCD_Enviar_Comando(0x06); // Cursor avanza solo
    LCD_Enviar_Comando(0x01); // Limpia pantalla
    Delay_ms(2);
}

void LCD_Limpiar(void)
{
    LCD_Enviar_Comando(LCD_CMD_LIMPIAR); // Borro la pantalla
    Delay_ms(2);
}

void LCD_Enviar_Texto(char *texto)
{
    // Mando caracter por caracter hasta encontrar el fin del string
    while (*texto)
        LCD_Enviar_Dato((uint8_t)*texto++);
}

void LCD_Ir_A_Linea(uint8_t linea)
{
    // Muevo el cursor al inicio de la linea elegida
    if(linea == 1)
        LCD_Enviar_Comando(LCD_CMD_LINEA1);
    else
        LCD_Enviar_Comando(LCD_CMD_LINEA2);
}

void LCD_Enviar_Numero(uint32_t numero)
{
    char buffer[12]; //Crea un arreglo para guardar los dígitos convertidos a caracteres.
    int i = 0; //Índice para ir guardando caracteres dentro del buffer.

    // Caso especial para mostrar el numero cero
    if(numero == 0)
    {
        LCD_Enviar_Dato('0'); //Envia directamente el carácter '0' al LCD.
        return;
    }

    // Paso el numero a caracteres
    // Los digitos quedan guardados al reves
    while(numero > 0) //Mientras todavía queden dígitos por extraer.
    {
        buffer[i++] = (numero % 10) + '0'; //obtiene el último dígito. convierte el número en carácter. Entonces guarda ese carácter en buffer[i] y después aumenta i.
        numero /= 10; //Elimina el último dígito.
    }

    // Los envio en el orden correcto
    while(i > 0) //Ahora recorre el buffer hacia atrás.
    {
        LCD_Enviar_Dato(buffer[--i]); //Primero baja i y luego envía el carácter.
    }
}

void LCD_TextoLinea1(char *texto)
{
    LCD_Enviar_Comando(LCD_CMD_LINEA1); // Voy a la primera linea
    LCD_Enviar_Texto(texto);
}

void LCD_TextoLinea2(char *texto)
{
    LCD_Enviar_Comando(LCD_CMD_LINEA2); // Voy a la segunda linea
    LCD_Enviar_Texto(texto);
}

// Algunas funciones para el juego
void Apagar_Leds(void)
{
    GPIOA->BSRR = (GPIO_BSRR_BR0 | GPIO_BSRR_BR1 | GPIO_BSRR_BR3 | GPIO_BSRR_BR4);
}

void Sonido_ON(uint16_t tono)
{
    TIM1->ARR = tono;
    TIM1->CCR3 = tono/2;
}

void Sonido_OFF(void)
{
    TIM1->CCR3 = 0;
}

void Tocar_Nota(uint16_t tono, uint32_t tiempo)
{
    Sonido_ON(tono);
    Delay_ms(tiempo);
    Sonido_OFF();
}

// Configuracion de la UART
void Configurar_UART1(void) {
    USART1->BRR = 80000000 / 9600;
    USART1->CR1 |= USART_CR1_TE | USART_CR1_RE | USART_CR1_RXNEIE | USART_CR1_UE;
    NVIC_EnableIRQ(USART1_IRQn);
}

void USART1_IRQHandler(void)
{
    if (USART1->ISR & USART_ISR_RXNE)
    {
        char dato = USART1->RDR;
        if (modo_juego == MODO_APP && estado_actual == ESTADO_INICIAL)
        {
            if (dato == '*')
            {
            	if (flag_secuencia_app)
				{
					rx_indice = 0;
					return;
				}
                rx_buffer[rx_indice] = '\0';
                if (rx_buffer[0] == 'S' && rx_buffer[1] == ':')
                {
                    limite_secuencia_app = 0;
                    for (int i = 2; i < rx_indice && i < MAX_SECUENCIA + 2; i++)
                    {
                        if (rx_buffer[i] == 'R')
                        {
                            if (limite_secuencia_app < MAX_SECUENCIA)
                                secuencia[limite_secuencia_app++] = 0;
                        }
                        else if (rx_buffer[i] == 'G')
                        {
                            if (limite_secuencia_app < MAX_SECUENCIA)
                                secuencia[limite_secuencia_app++] = 1;
                        }
                        else if (rx_buffer[i] == 'B')
                        {
                            if (limite_secuencia_app < MAX_SECUENCIA)
                                secuencia[limite_secuencia_app++] = 2;
                        }
                        else if (rx_buffer[i] == 'Y')
                        {
                            if (limite_secuencia_app < MAX_SECUENCIA)
                                secuencia[limite_secuencia_app++] = 3;
                        }
                    }
                    flag_secuencia_app = 1;
                }
                rx_indice = 0;
            }
            else
            {
                if (rx_indice < sizeof(rx_buffer) - 1)
                {
                    rx_buffer[rx_indice++] = dato;
                }
            }
        }
    }
}

void Inicializar_funciones(void)
{
	Configurar_Clock();
	Configurar_Pines();
	Configurar_Interrupciones();
	Configurar_PWM_Buzzer();
	Configurar_ADC();
	Configurar_I2C1();
	Configurar_UART1();
	LCD_Inicializar();
	Delay_ms(100);
	LCD_Limpiar();
}

void Mostrar_Color(uint8_t color, uint32_t tiempo)
{
    switch(color)
    {
        case 0: // Rojo
            GPIOA->ODR |= GPIO_ODR_OD4;
            Sonido_ON(2000);
            break;
        case 1: // Verde
            GPIOA->ODR |= GPIO_ODR_OD3;
            Sonido_ON(1500);
            break;
        case 2: // Azul
            GPIOA->ODR |= GPIO_ODR_OD1;
            Sonido_ON(1000);
            break;
        case 3: // Amarillo
            GPIOA->ODR |= GPIO_ODR_OD0;
            Sonido_ON(500);
            break;
    }
    Delay_ms(tiempo);
    Sonido_OFF();
    Apagar_Leds();
}

void Limpiar_Botones(void)
{
    flag_boton_rojo = 0;
    flag_boton_verde = 0;
    flag_boton_azul = 0;
    flag_boton_amarillo = 0;
}

void Estado_Apagado(void)
{
    Apagar_Leds();
    GPIOB->ODR &= ~(GPIO_ODR_OD3);
    Sonido_OFF();

    if (pantalla_apagado)
    {
        LCD_Limpiar();
        LCD_TextoLinea1("Simon Dice UNS");
        LCD_TextoLinea2("Pulsa POWER");
        pantalla_apagado = 0;
    }
}

void Lectura_pote(void)
{
	if (modo_juego == MODO_PUNTAJE) return;

	uint32_t lectura_pot = Leer_ADC();
	if (lectura_pot < 3800)
	{
		velocidad_juego = 600;
		dificultad = 1;
	}
	else if (3800 < lectura_pot && lectura_pot < 4000)
	{
		velocidad_juego = 400;
		dificultad = 2;
	}
	else
	{
		velocidad_juego = 200;
		dificultad = 3;
	}
}

void Mostrar_Dificultad(void)
{
	if (modo_juego == MODO_PUNTAJE) return;

	if (dificultad != dificultad_anterior)
	{
		dificultad_anterior = dificultad;
		LCD_Limpiar();

		if (modo_juego == MODO_LOCAL)
			LCD_TextoLinea1("MODO: LOCAL");
		else
			LCD_TextoLinea1("MODO: BLUETOOTH");

		LCD_TextoLinea2("Dificultad: ");
		LCD_Enviar_Numero(dificultad);

		mostrando_dificultad = 1;
		tiempo_mostrar_dificultad = ms_ticks;
	}

	if (mostrando_dificultad)
	{
		if ((ms_ticks - tiempo_mostrar_dificultad) >= 2000)
		{
			mostrando_dificultad = 0;
			LCD_Limpiar();

			if (modo_juego == MODO_LOCAL)
			{
				LCD_TextoLinea1("MODO: LOCAL");
				LCD_TextoLinea2("Rojo = Start");
			}
			else
			{
				LCD_TextoLinea1("MODO: BLUETOOTH");
				LCD_TextoLinea2("Ir a la APP");
			}
		}
	}
}

void Cambiar_Modo(void)
{
	if (flag_boton_mode)
	{
		flag_boton_mode = 0;
		if (modo_juego == MODO_LOCAL) modo_juego = MODO_APP;
		else if (modo_juego == MODO_APP) modo_juego = MODO_MULTIJUGADOR;
		else if (modo_juego == MODO_MULTIJUGADOR)
		{
			modo_juego = MODO_PUNTAJE;
			sub_modo_puntaje = 0;
		}
		else modo_juego = MODO_LOCAL;

		rx_indice = 0;
		flag_secuencia_app = 0;
		limite_secuencia_app = 0;
		jugador_actual = 1;

		Limpiar_Botones();
		LCD_Limpiar();

		if (modo_juego == MODO_LOCAL) LCD_TextoLinea1("MODO: LOCAL");
		else if (modo_juego == MODO_APP) LCD_TextoLinea1("MODO: BLUETOOTH");
		else if (modo_juego == MODO_MULTIJUGADOR) LCD_TextoLinea1("MODO: 1 VS 1");
		else if (modo_juego == MODO_PUNTAJE) LCD_TextoLinea1("MODO: PUNTAJES");

		if (modo_juego == MODO_PUNTAJE) LCD_TextoLinea2("Rojo = Ver/Sig");
		else LCD_TextoLinea2("Rojo = Start");

		Tocar_Nota(400, 30);
	}
}

void Acceso_Estado_Inicial(void)
{
	if (bandera_primera_vez_inicial)
	{
		LCD_Limpiar();
		if (modo_juego == MODO_LOCAL)
		{
		    LCD_TextoLinea1("MODO: LOCAL");
		    LCD_TextoLinea2("Rojo = Start");
		}
		else if (modo_juego == MODO_MULTIJUGADOR)
		{
		    LCD_TextoLinea1("MODO: 1 VS 1");
		    if(jugador_actual == 1) LCD_TextoLinea2("J1: Rojo Start");
		    else LCD_TextoLinea2("J2: Rojo Start");
		}
		else if (modo_juego == MODO_APP)
		{
		    LCD_TextoLinea1("MODO: BLUETOOTH");
		    LCD_TextoLinea2("Ir a la APP");
		}
		else if (modo_juego == MODO_PUNTAJE)
		{
			LCD_TextoLinea1("MODO: PUNTAJES");
		    LCD_TextoLinea2("Rojo = Ver/Sig");
		}

		Apagar_Leds();
		score = 0;

		if (modo_juego == MODO_LOCAL || modo_juego == MODO_MULTIJUGADOR)
		{
		    longitud_secuencia = 0;
		    indice_jugador = 0;
		    sub_estado_actual = SUB_GENERAR_PASO;
		}

		Tocar_Nota(1200, 20);

		Limpiar_Botones();
		flag_boton_mode = 0;
		flag_secuencia_app = 0;
		bandera_primera_vez_inicial = 0;
	}
}

void Atender_Modo_Puntaje(void)
{
	if (modo_juego == MODO_PUNTAJE && flag_boton_rojo) //si modo puntaje
	{
		flag_boton_rojo = 0;
		sub_modo_puntaje++;
		if (sub_modo_puntaje > 3) sub_modo_puntaje = 1;

		LCD_Limpiar();
		switch (sub_modo_puntaje) {
			case 1:
				LCD_TextoLinea1("LOCAL REC: ");
				LCD_Enviar_Numero(record_local);
				LCD_TextoLinea2("Ultimo: ");
				LCD_Enviar_Numero(ultimo_local);
				break;
			case 2:
				LCD_TextoLinea1("BT REC: ");
				LCD_Enviar_Numero(record_app);
				LCD_TextoLinea2("Ultimo: ");
				LCD_Enviar_Numero(ultimo_app);
				break;
			case 3:
				LCD_TextoLinea1("1VS1 Ult Partida");
				LCD_TextoLinea2("J1:");
				LCD_Enviar_Numero(score_j1);
				LCD_Enviar_Texto(" J2:");
				LCD_Enviar_Numero(score_j2);
				break;
		}
		Tocar_Nota(700, 40);
	}
}

void Efecto_parpadeo()
{
	GPIOA->ODR ^= (GPIO_ODR_OD0 | GPIO_ODR_OD1 | GPIO_ODR_OD3 | GPIO_ODR_OD4);
	for(int i = 0; i < 30; i++)
	{
		Delay_ms(10);
		if (flag_boton_rojo || flag_boton_mode || flag_secuencia_app || estado_actual == ESTADO_APAGADO)
			break;
	}
}

void Inicio_del_juego(void)
{
	if ((modo_juego == MODO_LOCAL && flag_boton_rojo) || (modo_juego == MODO_APP && flag_secuencia_app) || (modo_juego == MODO_MULTIJUGADOR && flag_boton_rojo))
	{
		flag_boton_rojo = 0;
		Apagar_Leds();
		LCD_Limpiar();

		if (modo_juego == MODO_APP)
		{
			LCD_TextoLinea1("Modo Bluetooth");
			LCD_TextoLinea2("Juego Recibido!");
			flag_secuencia_app = 0;
			longitud_secuencia = 1;
			sub_estado_actual = SUB_MOSTRAR_SECUENCIA;
		}
		else
		{
			LCD_TextoLinea1("Preparado?");
			LCD_TextoLinea2("Comenzando...");
			sub_estado_actual = SUB_GENERAR_PASO;
		}

		Delay_ms(500);
		estado_actual = ESTADO_JUEGO;
	}
}

void Sub_Generar_Paso(void)//agregar un nuevo color a la secuencia
{
	secuencia[longitud_secuencia] = (SysTick->VAL) % 4; //Val es el valor actual del contador SysTick Y cuando hago %4 obtengo siempre 0,1,2 o 3. (0 rojo, 1verde,2azul, 3amarillo)

	longitud_secuencia++; //aumento tamaño del arreglo

	LCD_Limpiar();
	LCD_TextoLinea1("Nivel: ");
	LCD_Enviar_Numero(longitud_secuencia);
	LCD_TextoLinea2("Memoriza...");
	Delay_ms(200);

	sub_estado_actual = SUB_MOSTRAR_SECUENCIA;
}

void Limpieza_y_pantalla(void)
{
	Limpiar_Botones();
	indice_jugador = 0;

	LCD_Limpiar();
	LCD_TextoLinea1("Nivel: ");
	LCD_Enviar_Numero(longitud_secuencia);
	LCD_TextoLinea2("Tu turno!");

	sub_estado_actual = SUB_ESPERAR_JUGADOR;
}

void Sub_Esperar_Jugador(void)
{
	if (flag_boton_rojo || flag_boton_verde || flag_boton_azul || flag_boton_amarillo) //Pregunta si se presionó algún botón de color.
	{
		uint8_t color_presionado = 0; //Crea una variable donde se guardará qué color tocó el jugador.

		if (flag_boton_rojo) { flag_boton_rojo = 0; color_presionado = 0; } //Si se tocó rojo, limpia la bandera y guarda 0. Lo mismo con los otros colores
		else if (flag_boton_verde) { flag_boton_verde = 0; color_presionado = 1; }
		else if (flag_boton_azul) { flag_boton_azul = 0; color_presionado = 2; }
		else if (flag_boton_amarillo) { flag_boton_amarillo = 0; color_presionado = 3; }

		Mostrar_Color(color_presionado, 100); //Enciende el LED y reproduce el sonido del color presionado durante 100 ms.

		if (color_presionado == secuencia[indice_jugador])//Compara el color presionado con el color que correspondía en la secuencia.
		{
			indice_jugador++; //Si acertó, avanza al siguiente color esperado.
			if (indice_jugador >= longitud_secuencia) //Pregunta si el jugador ya completó toda la secuencia actual.
			{
				score++;
				if (modo_juego == MODO_APP)
				{
					if (longitud_secuencia >= limite_secuencia_app) //Si ya llegó al final de la secuencia enviada por la app, ganó.
					{
						color_erroneo = 99;
						estado_actual = ESTADO_FINAL;
						bandera_primera_vez_final = 1; //Marca victoria con 99, pasa al estado final y permite que se muestre la pantalla final.
					}
					else //Si todavía quedan colores de la secuencia de la app, aumenta la cantidad de colores a mostrar y vuelve a mostrar la secuencia.
					{
						longitud_secuencia++;
						sub_estado_actual = SUB_MOSTRAR_SECUENCIA;
						Delay_ms(800);
					}
				}
				else
				{
					if (longitud_secuencia >= 15)
					{
						color_erroneo = 99;
						estado_actual = ESTADO_FINAL;
						bandera_primera_vez_final = 1;
					}
					else
					{
						sub_estado_actual = SUB_GENERAR_PASO;
					}
				}
			}
		}
		else
		{
			color_erroneo = color_presionado;
			estado_actual = ESTADO_FINAL;
			bandera_primera_vez_final = 1;
		}
		Delay_ms(50);
		tiempo_ultimo_rojo = ms_ticks;
		tiempo_ultimo_verde = ms_ticks;
		tiempo_ultimo_azul = ms_ticks;
		tiempo_ultimo_amarillo = ms_ticks;
		Limpiar_Botones();
	}
}

void Estado_Final(void)
{
	if (bandera_primera_vez_final)
	{
		if (modo_juego == MODO_LOCAL)
		{
			ultimo_local = score;
			if (score > record_local) record_local = score; //veo si hay nuevo record
		}
		else if (modo_juego == MODO_APP)
		{
			ultimo_app = score;
			if (score > record_app) record_app = score;

		}
		else if (modo_juego == MODO_MULTIJUGADOR)
		{
		    if(jugador_actual == 1) score_j1 = score;
		    else score_j2 = score;
		}

		LCD_Limpiar();
		if (color_erroneo == 99) LCD_TextoLinea1("GANASTE!");
		else LCD_TextoLinea1("PERDISTE");

		LCD_TextoLinea2("Puntos: ");
		LCD_Enviar_Numero(score);
		Apagar_Leds();

		if (color_erroneo == 99)
		{
			Tocar_Nota(1000, 150); Delay_ms(50);
			Tocar_Nota(1400, 150); Delay_ms(50);
			Tocar_Nota(1800, 350);
		}
		else
		{
			Tocar_Nota(1200, 200); Delay_ms(50);
			Tocar_Nota(900, 200); Delay_ms(50);
			Tocar_Nota(600, 500);
		}

		for (int i = 0; i < 3; i++) //
		{
			if (color_erroneo == 99) GPIOA->ODR |= (GPIO_ODR_OD4 | GPIO_ODR_OD3 | GPIO_ODR_OD1 | GPIO_ODR_OD0);
			else if (color_erroneo == 0) GPIOA->ODR |= GPIO_ODR_OD4;
			else if (color_erroneo == 1) GPIOA->ODR |= GPIO_ODR_OD3;
			else if (color_erroneo == 2) GPIOA->ODR |= GPIO_ODR_OD1;
			else if (color_erroneo == 3) GPIOA->ODR |= GPIO_ODR_OD0;

			Tocar_Nota(150, 300);
			Apagar_Leds();
			Delay_ms(200);
		}

		if(modo_juego == MODO_MULTIJUGADOR)
		{
		    if(jugador_actual == 1)
		    {
		    	LCD_Limpiar();
		    	LCD_TextoLinea1("Preparando");
		    	LCD_TextoLinea2("Jugador 2");
		        Delay_ms(2000);

		        jugador_actual = 2;
		        estado_actual = ESTADO_INICIAL;
		        bandera_primera_vez_inicial = 1;
                bandera_primera_vez_final = 0;
		        return;
		    }
		    else
		    {
		        LCD_Limpiar();
		        LCD_TextoLinea1("J1:");
		        LCD_Enviar_Numero(score_j1);
		        LCD_Enviar_Texto(" J2:");
		        LCD_Enviar_Numero(score_j2);
		        Delay_ms(3000);

		        LCD_Limpiar();
		        if(score_j1 > score_j2) LCD_TextoLinea1("Gana Jugador 1");
		        else if(score_j2 > score_j1) LCD_TextoLinea1("Gana Jugador 2");
		        else LCD_TextoLinea1("Empate!");
		        LCD_TextoLinea2("Rojo=Reiniciar");
		    }
		}
		else
		{
			LCD_Limpiar();
			LCD_TextoLinea1("Record: ");
			LCD_Enviar_Numero(modo_juego == MODO_LOCAL ? record_local : record_app);
			LCD_TextoLinea2("Ultimo: ");
			LCD_Enviar_Numero(score);
			Delay_ms(3000);

			LCD_Limpiar();
			LCD_TextoLinea1("Puntos: ");
			LCD_Enviar_Numero(score);
			LCD_TextoLinea2("Rojo=Reiniciar");
		}

		Limpiar_Botones();
		bandera_primera_vez_final = 0;
	}
}

void Reinicio_Juego(void)
{
	if (flag_boton_rojo)
	{
		flag_boton_rojo = 0;
		estado_actual = ESTADO_INICIAL;
		bandera_primera_vez_inicial = 1;
		flag_secuencia_app = 0;
		limite_secuencia_app = 0;
		rx_indice = 0;
        jugador_actual = 1;
	}

	flag_boton_verde = 0;
	flag_boton_azul = 0;
	flag_boton_amarillo = 0;
}

// Agregamos todas las funciones al main
int main(void)
{
	Inicializar_funciones();

	while (1)
	{
	    switch (estado_actual)
	    {
	        case ESTADO_APAGADO:
	        	Estado_Apagado();
	        	break;

	        case ESTADO_INICIAL:
	        	GPIOB->ODR |= GPIO_ODR_OD3;
	        	Lectura_pote();
	        	Mostrar_Dificultad();
	        	Cambiar_Modo();
	        	Acceso_Estado_Inicial();
	        	Efecto_parpadeo();
	        	Inicio_del_juego();
	        	Atender_Modo_Puntaje();
	        	break;

	        case ESTADO_JUEGO:
				switch (sub_estado_actual)
				{
					case SUB_GENERAR_PASO:
						Sub_Generar_Paso();
						break;
					case SUB_MOSTRAR_SECUENCIA:
						for (uint32_t i = 0; i < longitud_secuencia; i++)
						{
						    if(estado_actual == ESTADO_APAGADO) break;
						    Mostrar_Color(secuencia[i], velocidad_juego);
						    Delay_ms(velocidad_juego/2);
						}
						Limpieza_y_pantalla();
						break;
					case SUB_ESPERAR_JUGADOR:
						Sub_Esperar_Jugador();
						break;
				}
				break;

			case ESTADO_FINAL:
				Estado_Final();
				uint32_t leds_secuencia[4] = {GPIO_ODR_OD4, GPIO_ODR_OD3, GPIO_ODR_OD1, GPIO_ODR_OD0};
				for (int i = 0; i < 4; i++)
				{
					Apagar_Leds();
					GPIOA->ODR |= leds_secuencia[i];
					for(int j = 0; j < 15; j++)
					{
						Delay_ms(10);
						if (flag_boton_rojo || estado_actual == ESTADO_APAGADO) break;
					}
					if (flag_boton_rojo || estado_actual == ESTADO_APAGADO) break;
				}
				Reinicio_Juego();
				break;

	    }
	}
}
